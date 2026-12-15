using NEMEngine.Distribution;

internal static class ProjectLayoutChecks {
    public static void Run(ProjectService service, ProjectEntry project, string engine, string sdk, string root,
        EngineManifest legacy, Action<bool, string> check) {
        var old = ProjectLayout.Read(project.Descriptor);
        var installed = new InstalledEngine { Version = legacy.Version, Root = engine, ToolchainRoot = sdk };
        var updated = legacy with { ProjectLayoutVersion = 2 };
        string catalog = Path.Combine(engine, "engine.json");
        string PathInGame(string relative) => Path.Combine(old.Root, relative);
        void Reject(Action action) {
            try { action(); }
            catch (Exception e) when (e is InvalidDataException or IOException or InvalidOperationException) { return; }
            throw new Exception("不正な構成変更を許可しました");
        }
        Reject(() => service.PreviewLayoutUpgrade(project));
        DistributionStorage.Write(catalog, updated);
        string original = File.ReadAllText(project.Descriptor);
        string scripts = File.ReadAllText(old.ScriptProject).Replace("</Project>",
            "<ItemGroup><Reference Include=\"User\"><HintPath>../GameAssets/User.dll</HintPath></Reference></ItemGroup></Project>");
        File.WriteAllText(old.ScriptProject, scripts);
        foreach (string path in new[] { "Saved/Logs/engine.log", "Saved/SceneAssetRecovery/scene", "Saved/MaterialAssetRecovery/material",
            "Scripts/obj/cache", "Managed/Develop/GameScripts.dll", ".vs/IDE", "GameAssets/Keep.cs", "Packages/manifest.json" })
            DistributionStorage.WriteText(PathInGame(path), "keep");
        check(service.PreviewLayoutUpgrade(project).Contains("Recovery") && !Directory.Exists(PathInGame("Generated")), "移行の事前確認に失敗しました");
        using (File.Open(old.Session, FileMode.Open, FileAccess.ReadWrite, FileShare.Read))
            Reject(() => service.UpgradeLayout(project));
        DistributionStorage.WriteText(PathInGame("Generated/Library"), "conflict");
        Reject(() => service.UpgradeLayout(project));
        File.Delete(PathInGame("Generated/Library"));

        // 再バインド時の失敗で移動済みの設定とキャッシュも元に戻す
        File.Delete(Path.Combine(sdk, "dotnet.exe"));
        Reject(() => service.UpgradeLayout(project));
        check(File.ReadAllText(project.Descriptor) == original && File.ReadAllText(old.ScriptProject) == scripts &&
            File.Exists(PathInGame("Saved/Logs/engine.log")) && File.Exists(PathInGame("Scripts/obj/cache")) &&
            !Directory.Exists(PathInGame("ProjectSettings/Recovery")), "構成変更を復元できません");
        File.WriteAllText(Path.Combine(sdk, "dotnet.exe"), "sdk");
        string backup = service.UpgradeLayout(project);
        var layout = ProjectLayout.Read(project.Descriptor);
        check(layout.Version == 2 && ProjectService.Read(project.Descriptor).ProjectGUID == project.ProjectGUID &&
            File.ReadAllText(Path.Combine(backup, "Scripts/GameScripts.csproj")) == scripts, "設定の保護に失敗しました");
        check(File.ReadAllText(layout.ScriptProject).Contains("../../GameAssets/User.dll") &&
            File.ReadAllText(layout.Solution).Contains("../ProjectSettings/Scripts/GameScripts.csproj"), "追加の参照またはSolutionのパスが不正です");
        foreach (string path in new[] { "Generated/Logs/engine.log", "Generated/Intermediate/obj/cache", "Generated/.vs/IDE",
            "Generated/Managed/Develop/GameScripts.dll", "ProjectSettings/Recovery/MaterialAssetRecovery/material",
            "ProjectSettings/Recovery/SceneAssetRecovery/scene", "GameAssets/Keep.cs", "ProjectSettings/Packages/manifest.json" })
            check(File.ReadAllText(PathInGame(path)) == "keep", "移行先が不正です: " + path);
        Reject(() => service.UpgradeLayout(project));
        Reject(() => layout.RequireSupported(legacy));
        DistributionStorage.RemoveTree(layout.Output, layout.Root);
        ProjectService.Bind(project.Descriptor, installed);
        check(File.Exists(layout.Solution) && File.Exists(PathInGame("ProjectSettings/Recovery/SceneAssetRecovery/scene")), "再生成で復旧データが失われました");
        foreach (string kind in new[] { "2D", "3D" }) {
            var created = service.Create("構成確認" + kind, Path.Combine(root, "projects"), legacy.Version, kind);
            var current = ProjectLayout.Read(created.Descriptor);
            check(Directory.EnumerateFileSystemEntries(current.Root).All(path => Path.GetFileName(path) is
                "GameAssets" or "Generated" or "ProjectSettings" or ".gitignore" or ".gitattributes" || path.EndsWith(".nemproject")),
                "ルートに旧構成のファイルがあります");
            check(File.Exists(current.Solution) && File.Exists(current.ScriptProject) && File.Exists(Path.Combine(current.Output, "global.json")),
                "新規プロジェクトの構成が不正です");
            var renamed = service.Rename(created, created.Name + "変更");
            check(File.Exists(ProjectLayout.Read(renamed.Descriptor).Solution), "名前変更後のSolutionがありません");
        }
    }
}
