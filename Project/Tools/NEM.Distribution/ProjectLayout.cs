using System.Text.Json.Nodes;
using System.Xml.Linq;

namespace NEMEngine.Distribution;

// ゲームプロジェクトの共有設定とローカル生成物の配置
public sealed record ProjectLayout(string Descriptor, int Version) {
    public string Root => Path.GetDirectoryName(Descriptor)!;
    public string Output => Version == 2 ? Path.Combine(Root, "Generated") : Root;
    public string Library => Path.Combine(Output, "Library");
    public string Session => Path.Combine(Library, "EditorSession.lock");
    public string Solution => Path.Combine(Output, Path.GetFileNameWithoutExtension(Descriptor) + ".slnx");
    public string ScriptProject => Path.Combine(Version == 2 ? Path.Combine(Root, "ProjectSettings") : Root, "Scripts/GameScripts.csproj");

    public static ProjectLayout Read(string descriptor) {
        int version = JsonNode.Parse(File.ReadAllText(descriptor))?["layoutVersion"]?.GetValue<int>() ?? 1;
        if (version is not (1 or 2)) throw new InvalidDataException("対応していないプロジェクト構成です");
        return new(Path.GetFullPath(descriptor), version);
    }

    public static bool IsOrganized(string descriptor) {
        try { return File.Exists(descriptor) && Read(descriptor).Version == 2; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Text.Json.JsonException or InvalidOperationException) { return false; }
    }

    public void RequireSupported(EngineManifest engine) {
        if (engine.ProjectLayoutVersion < Version)
            throw new InvalidDataException("選択したエンジンはこのプロジェクト構成に対応していません。対応版を選択してください。");
    }

    // 手動で追加した参照とビルド設定を残してパスを更新する
    internal static string ConvertScripts(string path) {
        var project = XDocument.Load(path, LoadOptions.PreserveWhitespace);
        var root = project.Root ?? throw new InvalidDataException("GameScripts.csproj を読み込めません");
        var ns = root.Name.Namespace;
        string Relocate(string value) {
            string normalized = value.Replace('\\', '/');
            if (!normalized.StartsWith("../", StringComparison.Ordinal)) return value;
            string relative = normalized[3..];
            if (relative.StartsWith("Packages/", StringComparison.OrdinalIgnoreCase) ||
                relative.StartsWith("Scripts/", StringComparison.OrdinalIgnoreCase)) return value;
            if (relative.StartsWith("Library/", StringComparison.OrdinalIgnoreCase) ||
                relative.StartsWith("Managed/", StringComparison.OrdinalIgnoreCase)) return "../../Generated/" + relative;
            if (relative.StartsWith("ProjectSettings/", StringComparison.OrdinalIgnoreCase)) return "../" + relative[16..];
            return "../../" + relative;
        }

        foreach (var attribute in root.Descendants().Attributes().Where(a => a.Name.LocalName is "Project" or "Include" or "Remove" or "Update" or "Exclude"))
            attribute.Value = string.Join(';', attribute.Value.Split(';').Select(Relocate));
        foreach (var element in root.Descendants().Where(e => e.Name.LocalName is "HintPath" or "OutputPath" or "DocumentationFile"))
            element.Value = Relocate(element.Value);
        root.AddFirst("\n  ", new XElement(ns + "PropertyGroup",
            "\n    ", new XElement(ns + "NEMGameAssets", "$(MSBuildProjectDirectory)/../../GameAssets"),
            "\n    ", new XElement(ns + "BaseIntermediateOutputPath", "$(MSBuildProjectDirectory)/../../Generated/Intermediate/obj/"),
            "\n    ", new XElement(ns + "BaseOutputPath", "$(MSBuildProjectDirectory)/../../Generated/Intermediate/bin/"), "\n  "));
        return project.ToString(SaveOptions.DisableFormatting);
    }
}
