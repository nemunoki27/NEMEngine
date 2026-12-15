using System.Text.Json;
using System.Text.RegularExpressions;
using static NEM.ComponentBindingGen.BindingTypeLayout;
using static NEM.ComponentBindingGen.BindingArtifactStore;

namespace NEM.ComponentBindingGen;

// 入力と保存済みの成果物を照合する
internal static class BindingVerification {

    // 生成と同じ出力集合の差分を検査する
    internal static int Run(string manifestPath, string outNativeDir, string outCSDir, List<EnumModel> enums,
        List<ComponentModel> components, List<ComponentModel> bindings, List<ABIFieldModel> abiFields, List<ABILayoutModel> layouts) {

        int problems = 0;
        void Fail(string message) { ++problems; Console.Error.WriteLine($"[verify] {message}"); }

        var outputs = BindingGeneration.Build(outNativeDir, outCSDir, enums, components, bindings, abiFields, layouts);

        foreach (var output in outputs) CheckDrift(output.path, output.text, Fail);

        VerifyNativeDeclarations(manifestPath, enums, components, Fail);

        foreach (ComponentModel c in bindings) {
            for (int p = 0; p < c.Properties.Count; ++p) {
                if (!IsKnownKind(c.Properties[p].Kind)) {
                    Fail($"{c.ManagedType}.{c.Properties[p].ManagedName}: unsupported kind '{c.Properties[p].Kind}'.");
                }
            }
        }

        if (problems > 0) {
            Console.Error.WriteLine($"[ComponentBindingGen] verify FAILED with {problems} problem(s).");
            return 1;
        }
        Console.WriteLine($"[ComponentBindingGen] verify OK. components={components.Count} bindings={bindings.Count} abi={abiFields.Count}");
        return 0;
    }

    // C++の列挙値とコンポーネント直下のデータメンバーの公開漏れを検出する
    private static void VerifyNativeDeclarations(string manifestPath, List<EnumModel> enums, List<ComponentModel> components,
        Action<string> fail) {

        string root = Path.GetFullPath(Path.Combine(Path.GetDirectoryName(manifestPath)!, "../../../../.."));
        using var document = JsonDocument.Parse(File.ReadAllText(manifestPath));
        var metadata = document.RootElement.GetProperty("components").EnumerateArray().ToDictionary(item => item.GetProperty("id").GetInt32());
        var headers = new Dictionary<string, string>();
        string Header(string path) {
            if (!headers.TryGetValue(path, out var text)) {
                text = Regex.Replace(File.ReadAllText(Path.Combine(root, path)), @"//[^\r\n]*|/\*[\s\S]*?\*/", "");
                headers.Add(path, text);
            }
            return text;
        }

        foreach (var entry in document.RootElement.GetProperty("enums").EnumerateArray()) {
            string name = entry.GetProperty("nativeType").GetString()!;
            string header = Header(entry.GetProperty("nativeHeader").GetString()!);
            var match = Regex.Match(header, @"\benum\s+(?:class\s+)?" + Regex.Escape(name) + @"\s*[^;{]*\{([^}]*)\}");
            var names = match.Groups[1].Value.Split(',').Select(s => s.Split('=')[0].Trim()).Where(n => n.Length != 0).ToHashSet();
            if (name == "RenderPhase") names.Remove("Count");
            names.SymmetricExceptWith(enums.Single(e => e.NativeType == name).Members.Select(v => v.Name));
            if (names.Count != 0) fail($"{name}: enum mismatch: {string.Join(", ", names)}");
        }

        foreach (var component in components.Where(c => c.Exposure != "InternalOnly")) {
            var item = metadata[component.ID];
            var source = Header(component.NativeHeader);
            var fields = ReadFields(source, component.NativeType, fail).ToHashSet();
            if (item.TryGetProperty("settingsType", out var settings)) {
                string prefix = component.RecordAccessor.Length != 0 ? "settings." : "";
                fields.UnionWith(ReadFields(source, settings.GetString()!, fail).Select(n => prefix + n));
            }
            foreach (var property in component.Properties) {
                string[] path = property.NativeMember.Split('.');
                fields.Remove(path[0] == "settings" && path.Length > 1 ? "settings." + path[1] : path[0]);
            }
            fields.RemoveWhere(name => name.StartsWith("runtime", StringComparison.Ordinal));
            foreach (var category in new[] { "manualMembers", "internalMembers" }) {
                if (!item.TryGetProperty(category, out var members)) continue;
                foreach (var member in members.EnumerateArray()) {
                    if (!fields.Remove(member.GetString()!)) fail($"{component.NativeType}: obsolete {category} entry {member}");
                }
            }
            if (fields.Count != 0) fail($"{component.NativeType}: unclassified members: {string.Join(", ", fields.Order())}");
        }
    }

    private static IEnumerable<string> ReadFields(string source, string type, Action<string> fail) {
        var declaration = Regex.Match(source, @"\b(?:class|struct)\s+" + Regex.Escape(type) + @"\s*[^;{]*\{");
        if (!declaration.Success) {
            fail($"{type}: declaration not found");
            yield break;
        }
        // 関数本体と初期化リストを除き、同じ行の複数宣言も照合する
        int start = declaration.Index + declaration.Length;
        int depth = 1;
        var text = new System.Text.StringBuilder();
        for (int i = start; i < source.Length && depth != 0; ++i) {
            char ch = source[i];
            if (ch == '{') ++depth;
            else if (ch == '}') --depth;
            else if (depth == 1) text.Append(ch);
        }
        string body = Regex.Replace(text.ToString(), @"<[^;<>{}]+>|\([^();]*\)", m => m.Value[0] == '<' ? "" : "()");
        foreach (Match line in Regex.Matches(body, @"(?m)^[ \t]*(?!static |using |friend |return |const |void |enum |struct |class )[\w:]+[ \t]+(\w+[^\r\n;]*);")) {
            foreach (string part in line.Groups[1].Value.Split(',')) {
                var name = Regex.Match(part.Trim(), @"^(\w+)\s*(?:=|\[|$)");
                if (name.Success && name.Groups[1].Value != "operator") yield return name.Groups[1].Value;
            }
        }
    }
}
