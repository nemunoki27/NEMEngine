using System.Text.Json.Nodes;

namespace NEMEngine.Distribution;

public sealed partial class ProjectService {
    private ProjectLayoutMigration PrepareMigration(ProjectEntry project) {
        var current = Read(project.Descriptor);
        if (current.ProjectGUID != project.ProjectGUID || current.EngineVersion != project.EngineVersion)
            throw new IOException("プロジェクトの登録内容を確認してください");
        return new(ProjectLayout.Read(current.Descriptor), store.Resolve(current.EngineVersion));
    }

    public string PreviewLayoutUpgrade(ProjectEntry project) => PrepareMigration(project).Preview();

    public string UpgradeLayout(ProjectEntry project) {
        var migration = PrepareMigration(project);
        string backup = Path.Combine(store.Root, "Backups", project.ProjectGUID, Guid.NewGuid().ToString("N"));
        migration.Apply(backup);
        return backup;
    }
}

// 大容量のアセットとGit履歴は移動せず、設定と生成物だけを整理する
internal sealed class ProjectLayoutMigration {
    private readonly ProjectLayout original;
    private readonly ProjectLayout target;
    private readonly InstalledEngine engine;
    private readonly JsonObject descriptor;
    private readonly List<(string Source, string Destination)> moves = [];

    public ProjectLayoutMigration(ProjectLayout layout, InstalledEngine installed) {
        original = layout;
        target = layout with { Version = 2 };
        engine = installed;
        if (layout.Version == 2) throw new InvalidOperationException("既に新しい構成です");
        target.RequireSupported(EngineValidation.Read(engine.Root));
        descriptor = JsonNode.Parse(File.ReadAllText(layout.Descriptor))!.AsObject();
        if ((string?)descriptor["assetsDirectory"] != "GameAssets" || (string?)descriptor["packagesDirectory"] != "Packages" ||
            (string?)descriptor["projectSettingsDirectory"] != "ProjectSettings" || !File.Exists(layout.ScriptProject) ||
            Directory.GetFiles(layout.Root, "*.nemproject").Length != 1 || Path.GetPathRoot(layout.Root) == layout.Root)
            throw new InvalidDataException("標準構成のゲームプロジェクトを指定してください");
        foreach (string path in new[] { layout.Root, layout.Descriptor, layout.ScriptProject, layout.Solution,
            target.Solution, Path.Combine(target.Library, "EngineBinding.props"), Path.Combine(target.Output, "global.json"),
            Path.Combine(layout.Root, "Library/EngineBinding.props"), Path.Combine(layout.Root, ".gitignore"),
            Path.Combine(layout.Root, "ProjectSettings/ManagedScripting.json"), Path.Combine(layout.Root, "Saved") })
            CheckPath(path);

        Add("UserSettings", "ProjectSettings/UserSettings");
        foreach (string generated in new[] { target.Solution, Path.Combine(target.Output, "global.json"), Path.Combine(target.Library, "EngineBinding.props") })
            if (Path.Exists(generated)) throw new IOException("移動先に同名の項目があります: " + generated);
        Add("Scripts/obj", "Generated/Intermediate/obj");
        Add("Scripts/bin", "Generated/Intermediate/bin");
        Add("Scripts", "ProjectSettings/Scripts");
        Add("Packages", "ProjectSettings/Packages");
        foreach (string name in new[] { "Library", "Managed", ".vs", "global.json", Path.GetFileName(layout.Solution) })
            Add(name, "Generated/" + name);
        string saved = Path.Combine(layout.Root, "Saved");
        if (Directory.Exists(saved)) {
            foreach (string path in Directory.EnumerateFileSystemEntries(saved)) {
                string name = Path.GetFileName(path);
                string parent = name.EndsWith("AssetRecovery", StringComparison.OrdinalIgnoreCase) ? "ProjectSettings/Recovery/" :
                    name is "Logs" or "Cache" ? "Generated/" : "Generated/Saved/";
                Add("Saved/" + name, parent + name);
            }
        }
    }

    private void CheckPath(string path) {
        for (string? current = path; current != null && DistributionStorage.IsInside(current, original.Root); current = Path.GetDirectoryName(current)) {
            if (Path.Exists(current) && (File.GetAttributes(current) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("リンクを含むパスは移行できません: " + current);
        }
    }

    private void Add(string from, string to) {
        string source = DistributionStorage.Child(original.Root, from);
        if (!Path.Exists(source)) return;
        string destination = DistributionStorage.Child(original.Root, to);
        CheckPath(source);
        CheckPath(destination);
        if (Path.Exists(destination)) throw new IOException("移動先に同名の項目があります: " + destination);
        moves.Add((source, destination));
    }

    public string Preview() {
        RequireClosed();
        string Relative(string path) => Path.GetRelativePath(original.Root, path);
        return string.Join("\n", moves.Select(move => Relative(move.Source) + " → " + Relative(move.Destination))) +
            "\n\n更新する設定\n" + Relative(original.Descriptor) + "、GameScripts.csproj、ManagedScripting.json、.gitignore";
    }

    private void RequireClosed() {
        if (ProjectService.IsRunning(original.Descriptor) ||
            (OperatingSystem.IsWindows() && File.Exists(original.Solution) && VisualStudioInstances.IsOpen(original.Solution)))
            throw new IOException("EditorとVisual Studioのソリューションを閉じてください");
        foreach (string path in new[] { original.Descriptor, original.ScriptProject, original.Solution }) {
            if (File.Exists(path)) using (File.Open(path, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) { }
        }
    }

    public void Apply(string? backup) {
        if (backup != null) RequireClosed();
        string scripts = ProjectLayout.ConvertScripts(original.ScriptProject);
        string settings = Path.Combine(original.Root, "ProjectSettings/ManagedScripting.json");
        var scripting = File.Exists(settings) ? JsonNode.Parse(File.ReadAllText(settings))!.AsObject() : new JsonObject();
        if (scripting["project"] == null || ((string?)scripting["project"])?.Replace('\\', '/') == "Scripts/GameScripts.csproj")
            scripting["project"] = "ProjectSettings/Scripts/GameScripts.csproj";
        string ignore = Path.Combine(original.Root, ".gitignore");
        string rules = File.Exists(ignore) ? File.ReadAllText(ignore) : "";
        foreach (string rule in new[] { "Generated/", "/ProjectSettings/Recovery/", "/ProjectSettings/UserSettings/" }) {
            if (!rules.Split('\n').Any(line => line.Trim() == rule))
                rules = rules.TrimEnd('\r', '\n') + Environment.NewLine + rule + Environment.NewLine;
        }

        var undo = new Stack<Action>();
        void EnsureDirectory(string directory) {
            if (Directory.Exists(directory)) return;
            EnsureDirectory(Path.GetDirectoryName(directory)!);
            Directory.CreateDirectory(directory);
            undo.Push(() => Directory.Delete(directory));
        }
        void Move(string from, string to) {
            if (Directory.Exists(from)) Directory.Move(from, to);
            else File.Move(from, to);
        }
        try {
            if (backup != null) {
                foreach (string file in new[] { original.Descriptor, original.ScriptProject, settings, ignore,
                    original.Solution, Path.Combine(original.Root, "global.json"), Path.Combine(original.Library, "EngineBinding.props") }) {
                    if (!File.Exists(file)) continue;
                    string copy = DistributionStorage.Child(backup, Path.GetRelativePath(original.Root, file));
                    Directory.CreateDirectory(Path.GetDirectoryName(copy)!);
                    File.Copy(file, copy);
                }
            }
            foreach (var (source, destination) in moves) {
                EnsureDirectory(Path.GetDirectoryName(destination)!);
                Move(source, destination);
                undo.Push(() => Move(destination, source));
            }
            string saved = Path.Combine(original.Root, "Saved");
            if (Directory.Exists(saved)) {
                Directory.Delete(saved);
                undo.Push(() => Directory.CreateDirectory(saved));
            }
            EnsureDirectory(target.Library);
            if (backup != null) {
                foreach (string file in new[] { target.Descriptor, target.ScriptProject, settings, ignore, target.Solution,
                    Path.Combine(target.Output, "global.json"), Path.Combine(target.Library, "EngineBinding.props") }) {
                    byte[]? bytes = File.Exists(file) ? File.ReadAllBytes(file) : null;
                    undo.Push(() => {
                        if (bytes == null) File.Delete(file);
                        else if (!File.Exists(file) || !File.ReadAllBytes(file).SequenceEqual(bytes)) File.WriteAllBytes(file, bytes);
                    });
                }
            }
            DistributionStorage.WriteText(target.ScriptProject, scripts);
            DistributionStorage.Write(settings, scripting);
            DistributionStorage.WriteText(ignore, rules);
            descriptor["layoutVersion"] = target.Version;
            descriptor["packagesDirectory"] = "ProjectSettings/Packages";
            DistributionStorage.Write(target.Descriptor, descriptor);
            ProjectService.Bind(target.Descriptor, engine);
        } catch (Exception failure) {
            if (backup == null) throw;
            var errors = new List<Exception> { failure };
            while (undo.TryPop(out var restore)) {
                try { restore(); } catch (Exception error) { errors.Add(error); }
            }
            if (errors.Count != 1) throw new AggregateException("復元に失敗しました。バックアップを確認してください: " + backup, errors);
            throw;
        }
    }
}
