using System.Text;
using static NEM.ComponentBindingGen.BindingTypeLayout;
using static NEM.ComponentBindingGen.BindingOutputText;

namespace NEM.ComponentBindingGen;

// NativeのComponent接続と登録処理を生成する
internal static class NativeBindingEmitter {

    // Component接続の宣言を生成する
    internal static string EmitNativeHeader() {
        var sb = new StringBuilder();
        sb.Append(NativeBanner());
        sb.Append("#pragma once\n\n");
        sb.Append("#include <Engine/Core/Scripting/Managed/ManagedScriptTypes.h>\n\n");
        sb.Append("namespace Engine { class AnimationPropertyRegistry; }\n\n");
        sb.Append("namespace Engine::GeneratedComponentBindings {\n\n");
        sb.Append("\tvoid RegisterAnimationProperties(AnimationPropertyRegistry& registry);\n\n");
        sb.Append("\t// Componentの型とプロパティ番号で操作を振り分ける\n");
        sb.Append("\tManagedStatus GetComponentProperty(ManagedNativeEntity entity, int32_t typeID, int32_t propertyID, void* outValue, int32_t valueSize);\n");
        sb.Append("\tManagedStatus SetComponentProperty(ManagedNativeEntity entity, int32_t typeID, int32_t propertyID, const void* value, int32_t valueSize);\n");
        sb.Append("\tManagedStatus GetComponentStringProperty(ManagedNativeEntity entity, int32_t typeID, int32_t propertyID, char* buffer, int32_t capacity, int32_t* written);\n");
        sb.Append("\tManagedStatus SetComponentStringProperty(ManagedNativeEntity entity, int32_t typeID, int32_t propertyID, const char* utf8, int32_t length);\n\n");
        sb.Append("} // namespace Engine::GeneratedComponentBindings\n");
        return sb.ToString();
    }

    // Component別処理と振分けを生成する
    internal static string EmitNativeCpp(List<ComponentModel> components, Dictionary<string, EnumModel> enumByName) {
        var sb = new StringBuilder();
        sb.Append(NativeBanner());
        sb.Append("#include \"ManagedComponentBindings.generated.h\"\n\n");
        sb.Append("#include <Engine/Core/Animation/Properties/AnimationPropertyRegistry.h>\n");
        sb.Append("#include <Engine/Core/Scripting/Managed/ManagedScriptUtility.h>\n");
        sb.Append("#include <Engine/Core/Foundation/Identity/UUID.h>\n");
        if (components.SelectMany(c => c.Properties).Any(p => p.Kind == "EntityRef" || p.Kind == "SceneEntityRef")) {
            sb.Append("#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>\n");
            sb.Append("#include <Engine/Core/World/Scene/Utility/SceneObjectUtility.h>\n");
            sb.Append("#include <Engine/Core/World/Scene/Utility/SceneEntityReference.h>\n");
        }
        foreach (string header in components.Select(c => c.NativeHeader).Where(h => !string.IsNullOrEmpty(h)).Distinct().OrderBy(h => h, StringComparer.Ordinal)) {
            sb.Append($"#include <{header}>\n");
        }
        sb.Append("\n#include <cstring>\n#include <cmath>\n\n");
        sb.Append("namespace Engine::GeneratedComponentBindings {\n\n");

        sb.Append("\tnamespace {\n\n");
        foreach (var type in enumByName.Values) {
            foreach (var member in type.Members) {
                sb.Append($"\t\tstatic_assert(static_cast<int64_t>({type.NativeType}::{member.Name}) == {member.Value}LL);\n");
            }
        }
        sb.Append("\n");
        sb.Append("\t\tint32_t BindingIndexOf(int32_t typeID) {\n");
        sb.Append("\t\t\tswitch (typeID) {\n");
        for (int i = 0; i < components.Count; ++i) {
            sb.Append($"\t\t\tcase {components[i].ID}: return {i};\n");
        }
        sb.Append("\t\t\tdefault: return -1;\n");
        sb.Append("\t\t\t}\n");
        sb.Append("\t\t}\n\n");

        // Component別の操作を生成する
        for (int i = 0; i < components.Count; ++i) {
            EmitCppComponentHandlers(sb, components[i], enumByName);
        }
        sb.Append("\t} // anonymous namespace\n\n");
        AnimationPropertyBindingEmitter.Emit(sb, components);

        // 型番号で操作を振り分ける
        EmitCppDispatch(sb, components, "GetComponentProperty", "GetProp", "void* outValue, int32_t valueSize", "outValue, valueSize", checkOut: true);
        EmitCppDispatch(sb, components, "SetComponentProperty", "SetProp", "const void* value, int32_t valueSize", "value, valueSize", checkOut: false, valueArg: "value");
        EmitCppStringDispatch(sb, components);

        sb.Append("} // namespace Engine::GeneratedComponentBindings\n");
        return sb.ToString();
    }

    // Componentの値と文字列の操作を生成する
    internal static void EmitCppComponentHandlers(StringBuilder sb, ComponentModel comp, Dictionary<string, EnumModel> enumByName) {

        string nt = comp.NativeType;
        string resolve = string.IsNullOrEmpty(comp.RecordAccessor)
            ? $"\t\t\t{nt}* c = world.TryGetComponentForBinding<{nt}>(entity);\n"
            : $"\t\t\tauto* c = {comp.RecordAccessor}(world, entity);\n";

        // 対象のない処理は未使用引数を明示して不正引数を返す
        var podGet = new List<int>();
        var podSet = new List<int>();
        var strGet = new List<int>();
        var strSet = new List<int>();
        for (int p = 0; p < comp.Properties.Count; ++p) {
            PropertyModel prop = comp.Properties[p];
            bool isString = prop.Kind == "String";
            if (isString) {
                strGet.Add(p);
                if (!prop.ReadOnly) strSet.Add(p);
            } else {
                podGet.Add(p);
                if (!prop.ReadOnly) podSet.Add(p);
            }
        }

        // 値の取得
        string unused = podGet.Count == 0 ? "[[maybe_unused]] " : string.Empty;
        sb.Append($"\t\tManagedStatus {comp.ManagedType}_GetProp({unused}ECSWorld& world, {unused}const Entity& entity, " +
            $"{unused}int32_t propertyID, {unused}void* out, {unused}int32_t size) {{\n");
        if (podGet.Count == 0) {
            sb.Append("\t\t\treturn ManagedStatus::InvalidArgument;\n\t\t}\n\n");
        } else {
            sb.Append(resolve);
            sb.Append("\t\t\tif (!c) { return ManagedStatus::InvalidArgument; }\n");
            sb.Append("\t\t\tswitch (propertyID) {\n");
            foreach (int p in podGet) {
                sb.Append($"\t\t\tcase {comp.Properties[p].ID}: {{\n");
                EmitCppGet(sb, comp.Properties[p]);
                sb.Append("\t\t\t}\n");
            }
            sb.Append("\t\t\tdefault: return ManagedStatus::InvalidArgument;\n");
            sb.Append("\t\t\t}\n\t\t}\n\n");
        }

        // 値の設定
        unused = podSet.Count == 0 ? "[[maybe_unused]] " : string.Empty;
        sb.Append($"\t\tManagedStatus {comp.ManagedType}_SetProp({unused}ECSWorld& world, {unused}const Entity& entity, " +
            $"{unused}int32_t propertyID, {unused}const void* value, {unused}int32_t size) {{\n");
        if (podSet.Count == 0) {
            sb.Append("\t\t\treturn ManagedStatus::InvalidArgument;\n\t\t}\n\n");
        } else {
            sb.Append(resolve);
            sb.Append("\t\t\tif (!c) { return ManagedStatus::InvalidArgument; }\n");
            if (comp.TrackSettings) sb.Append("\t\t\tconst auto previous = c->GetSettingsState();\n");
            sb.Append("\t\t\tswitch (propertyID) {\n");
            foreach (int p in podSet) {
                sb.Append($"\t\t\tcase {comp.Properties[p].ID}: {{\n");
                EmitCppSet(sb, comp.Properties[p], enumByName, nt, comp.TrackSettings);
                sb.Append("\t\t\t}\n");
            }
            sb.Append("\t\t\tdefault: return ManagedStatus::InvalidArgument;\n");
            sb.Append("\t\t\t}\n\t\t}\n\n");
        }

        // 文字列の取得
        unused = strGet.Count == 0 ? "[[maybe_unused]] " : string.Empty;
        sb.Append($"\t\tManagedStatus {comp.ManagedType}_GetStr({unused}ECSWorld& world, {unused}const Entity& entity, " +
            $"{unused}int32_t propertyID, {unused}char* buffer, {unused}int32_t capacity, {unused}int32_t* written) {{\n");
        if (strGet.Count == 0) {
            sb.Append("\t\t\treturn ManagedStatus::InvalidArgument;\n\t\t}\n\n");
        } else {
            sb.Append(resolve);
            sb.Append("\t\t\tif (!c) { return ManagedStatus::InvalidArgument; }\n");
            sb.Append("\t\t\tswitch (propertyID) {\n");
            foreach (int p in strGet) {
                sb.Append($"\t\t\tcase {comp.Properties[p].ID}: {{\n");
                sb.Append($"\t\t\t\tconst std::string& s = c->{comp.Properties[p].NativeMember};\n");
                sb.Append("\t\t\t\tconst int32_t needed = static_cast<int32_t>(s.size());\n");
                sb.Append("\t\t\t\tif (written) { *written = needed; }\n");
                sb.Append("\t\t\t\tif (!buffer || capacity < needed) { return ManagedStatus::BufferTooSmall; }\n");
                sb.Append("\t\t\t\tif (needed > 0) { std::memcpy(buffer, s.data(), static_cast<size_t>(needed)); }\n");
                sb.Append("\t\t\t\treturn ManagedStatus::Ok;\n");
                sb.Append("\t\t\t}\n");
            }
            sb.Append("\t\t\tdefault: return ManagedStatus::InvalidArgument;\n");
            sb.Append("\t\t\t}\n\t\t}\n\n");
        }

        // 文字列の設定
        unused = strSet.Count == 0 ? "[[maybe_unused]] " : string.Empty;
        sb.Append($"\t\tManagedStatus {comp.ManagedType}_SetStr({unused}ECSWorld& world, {unused}const Entity& entity, " +
            $"{unused}int32_t propertyID, {unused}const char* utf8, {unused}int32_t length) {{\n");
        if (strSet.Count == 0) {
            sb.Append("\t\t\treturn ManagedStatus::InvalidArgument;\n\t\t}\n\n");
        } else {
            sb.Append(resolve);
            sb.Append("\t\t\tif (!c) { return ManagedStatus::InvalidArgument; }\n");
            sb.Append("\t\t\tswitch (propertyID) {\n");
            foreach (int p in strSet) {
                sb.Append($"\t\t\tcase {comp.Properties[p].ID}: {{\n");
                sb.Append($"\t\t\t\tc->{comp.Properties[p].NativeMember} = (utf8 && length > 0) ? std::string(utf8, static_cast<size_t>(length)) : std::string();\n");
                sb.Append($"\t\t\t\tworld.MarkComponentModified<{nt}>(entity);\n");
                sb.Append("\t\t\t\treturn ManagedStatus::Ok;\n");
                sb.Append("\t\t\t}\n");
            }
            sb.Append("\t\t\tdefault: return ManagedStatus::InvalidArgument;\n");
            sb.Append("\t\t\t}\n\t\t}\n\n");
        }
    }

    // 型に応じた値の取得を生成する
    internal static void EmitCppGet(StringBuilder sb, PropertyModel prop) {
        string m = prop.NativeMember;
        switch (prop.Kind) {
            case "Bool":
                sb.Append("\t\t\t\tif (size < 4) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append($"\t\t\t\t*reinterpret_cast<int32_t*>(out) = c->{m} ? 1 : 0;\n");
                break;
            case "Enum": {
                sb.Append("\t\t\t\tif (size < 4) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append($"\t\t\t\t*reinterpret_cast<int32_t*>(out) = static_cast<int32_t>(c->{m});\n");
                break;
            }
            case "AssetRef":
                sb.Append("\t\t\t\tif (size < static_cast<int32_t>(sizeof(ManagedAssetGUID))) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append($"\t\t\t\t*reinterpret_cast<ManagedAssetGUID*>(out) = ToManagedAssetGUID(c->{m});\n");
                break;
            case "SceneEntityRef":
                sb.Append("\t\t\t\tif (size < static_cast<int32_t>(sizeof(ManagedNativeEntity))) { return ManagedStatus::InvalidArgument; }\n");
                string resolved = $"c->{m}.Resolve(world, entity)";
                if (prop.RuntimeEntityID is string runtimeID) resolved = $"c->{runtimeID} ? world.FindByUUID(c->{runtimeID}) : {resolved}";
                sb.Append($"\t\t\t\tconst Entity target = {resolved};\n");
                sb.Append("\t\t\t\t*reinterpret_cast<ManagedNativeEntity*>(out) = world.IsAlive(target) ? MakeNativeEntity(world, target) : MakeNullNativeEntity();\n");
                break;
            case "EntityRef":
                sb.Append("\t\t\t\tif (size < static_cast<int32_t>(sizeof(ManagedNativeEntity))) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append($"\t\t\t\tconst Entity target = SceneObjectUtility::FindByLocalFileID(world, SceneObjectUtility::GetSceneInstanceID(world, entity), c->{m});\n");
                sb.Append("\t\t\t\t*reinterpret_cast<ManagedNativeEntity*>(out) = world.IsAlive(target) ? MakeNativeEntity(world, target) : MakeNullNativeEntity();\n");
                break;
            default: {
                (_, int podSize) = PODInfo(prop.Kind);
                sb.Append($"\t\t\t\tif (size < {podSize}) {{ return ManagedStatus::InvalidArgument; }}\n");
                sb.Append($"\t\t\t\tstd::memcpy(out, &(c->{m}), {podSize});\n");
                break;
            }
        }
        sb.Append("\t\t\t\treturn ManagedStatus::Ok;\n");
    }

    // 型に応じた値の設定を生成する
    internal static void EmitCppSet(StringBuilder sb, PropertyModel prop,
        Dictionary<string, EnumModel> enumByName, string nativeType, bool trackSettings = false) {
        string m = prop.NativeMember;
        switch (prop.Kind) {
            case "Bool":
                sb.Append("\t\t\t\tif (size < 4) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append($"\t\t\t\tc->{m} = (*reinterpret_cast<const int32_t*>(value)) != 0;\n");
                break;
            case "Enum": {
                EnumModel e = enumByName[prop.EnumType!];
                sb.Append("\t\t\t\tif (size < 4) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append("\t\t\t\tconst int32_t incoming = *reinterpret_cast<const int32_t*>(value);\n");
                if (e.ManagedType.EndsWith("Flags", StringComparison.Ordinal)) {
                    long mask = e.Members.Aggregate(0L, (bits, member) => bits | member.Value);
                    sb.Append($"\t\t\t\tif ((static_cast<uint32_t>(incoming) & ~{mask}u) != 0) return ManagedStatus::InvalidArgument;\n");
                } else {
                    string allowed = string.Join(" && ", e.Members.Select(member => $"incoming != {member.Value}"));
                    sb.Append($"\t\t\t\tif ({allowed}) return ManagedStatus::InvalidArgument;\n");
                }
                sb.Append($"\t\t\t\tc->{m} = static_cast<{e.NativeType}>(*reinterpret_cast<const int32_t*>(value));\n");
                break;
            }
            case "AssetRef":
                sb.Append("\t\t\t\tif (size < static_cast<int32_t>(sizeof(ManagedAssetGUID))) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append($"\t\t\t\tc->{m} = ToAssetID(*reinterpret_cast<const ManagedAssetGUID*>(value));\n");
                break;
            case "SceneEntityRef":
                sb.Append("\t\t\t\tif (size < static_cast<int32_t>(sizeof(ManagedNativeEntity))) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append("\t\t\t\tconst ManagedNativeEntity targetNative = *reinterpret_cast<const ManagedNativeEntity*>(value);\n");
                sb.Append("\t\t\t\tconst Entity target = ResolveEntity(targetNative);\n");
                sb.Append("\t\t\t\tif (targetNative.IsValid() && (ResolveWorld(targetNative) != &world || !world.IsAlive(target))) return ManagedStatus::InvalidArgument;\n");
                if (prop.RequiredComponent != null) {
                    sb.Append($"\t\t\t\tif (targetNative.IsValid() && !world.TryGetComponentForBinding<{prop.RequiredComponent}>(target)) return ManagedStatus::InvalidArgument;\n");
                }
                sb.Append($"\t\t\t\tc->{m} = targetNative.IsValid() ? SceneEntityReference::FromEntity(world, target) : SceneEntityReference{{}};\n");
                if (prop.RuntimeEntityID is string runtimeID)
                    sb.Append($"\t\t\t\tc->{runtimeID} = targetNative.IsValid() ? world.GetUUID(target) : UUID{{}};\n");
                break;
            case "EntityRef":
                sb.Append("\t\t\t\tif (size < static_cast<int32_t>(sizeof(ManagedNativeEntity))) { return ManagedStatus::InvalidArgument; }\n");
                sb.Append("\t\t\t\tconst ManagedNativeEntity targetNative = *reinterpret_cast<const ManagedNativeEntity*>(value);\n");
                sb.Append("\t\t\t\tconst Entity target = ResolveEntity(targetNative);\n");
                sb.Append("\t\t\t\tconst SceneObjectComponent* sceneObject = ResolveWorld(targetNative) == &world && world.IsAlive(target) ? world.TryGetComponent<SceneObjectComponent>(target) : nullptr;\n");
                sb.Append("\t\t\t\tif (targetNative.IsValid() && (!sceneObject || sceneObject->sceneInstanceID != SceneObjectUtility::GetSceneInstanceID(world, entity))) return ManagedStatus::InvalidArgument;\n");
                sb.Append($"\t\t\t\tc->{m} = sceneObject ? sceneObject->localFileID : UUID{{}};\n");
                break;
            default: {
                (_, int podSize) = PODInfo(prop.Kind);
                sb.Append($"\t\t\t\tif (size < {podSize}) {{ return ManagedStatus::InvalidArgument; }}\n");
                if (prop.Kind is "Float" or "Vector2" or "Vector3" or "Vector4" or "Color3" or "Color4" or "Quaternion") {
                    string permit = prop.AllowNegativeInfinity ? " && !(std::isinf(number) && number < 0.0f)" : "";
                    sb.Append($"\t\t\t\tfor (int index = 0; index < {podSize / 4}; ++index) {{\n");
                    sb.Append("\t\t\t\t\tfloat number; std::memcpy(&number, static_cast<const char*>(value) + index * sizeof(float), sizeof(float));\n");
                    sb.Append($"\t\t\t\t\tif (!std::isfinite(number){permit}) return ManagedStatus::InvalidArgument;\n\t\t\t\t}}\n");
                }
                if (prop.Kind == "Double") {
                    sb.Append("\t\t\t\tdouble number; std::memcpy(&number, value, sizeof(number));\n");
                    sb.Append("\t\t\t\tif (!std::isfinite(number)) return ManagedStatus::InvalidArgument;\n");
                }
                sb.Append($"\t\t\t\tstd::memcpy(&(c->{m}), value, {podSize});\n");
                break;
            }
        }
        if (trackSettings) sb.Append("\t\t\t\tc->OnSettingsChanged(previous);\n");
        sb.Append($"\t\t\t\tworld.MarkComponentModified<{nativeType}>(entity);\n");
        sb.Append("\t\t\t\treturn ManagedStatus::Ok;\n");
    }

    // Component番号で値の操作を振り分ける
    internal static void EmitCppDispatch(StringBuilder sb, List<ComponentModel> components, string fnName, string handler,
        string extraParams, string extraArgs, bool checkOut, string? valueArg = null) {

        sb.Append($"\tManagedStatus {fnName}(ManagedNativeEntity entity, int32_t typeID, int32_t propertyID, {extraParams}) {{\n");
        sb.Append("\t\tECSWorld* world = ResolveWorld(entity);\n");
        sb.Append("\t\tconst Entity resolved = ResolveEntity(entity);\n");
        sb.Append("\t\tif (!world || !world->IsAlive(resolved)) { return ManagedStatus::InvalidEntityHandle; }\n");
        if (checkOut) {
            sb.Append("\t\tif (!outValue) { return ManagedStatus::InvalidArgument; }\n");
        } else if (valueArg != null) {
            sb.Append($"\t\tif (!{valueArg}) {{ return ManagedStatus::InvalidArgument; }}\n");
        }
        sb.Append("\t\tswitch (BindingIndexOf(typeID)) {\n");
        for (int i = 0; i < components.Count; ++i) {
            sb.Append($"\t\tcase {i}: return {components[i].ManagedType}_{handler}(*world, resolved, propertyID, {extraArgs});\n");
        }
        sb.Append("\t\tdefault: return ManagedStatus::InvalidArgument;\n");
        sb.Append("\t\t}\n\t}\n\n");
    }

    // Component番号で文字列の操作を振り分ける
    internal static void EmitCppStringDispatch(StringBuilder sb, List<ComponentModel> components) {
        sb.Append("\tManagedStatus GetComponentStringProperty(ManagedNativeEntity entity, int32_t typeID, int32_t propertyID, char* buffer, int32_t capacity, int32_t* written) {\n");
        sb.Append("\t\tECSWorld* world = ResolveWorld(entity);\n");
        sb.Append("\t\tconst Entity resolved = ResolveEntity(entity);\n");
        sb.Append("\t\tif (!world || !world->IsAlive(resolved)) { return ManagedStatus::InvalidEntityHandle; }\n");
        sb.Append("\t\tswitch (BindingIndexOf(typeID)) {\n");
        for (int i = 0; i < components.Count; ++i) {
            sb.Append($"\t\tcase {i}: return {components[i].ManagedType}_GetStr(*world, resolved, propertyID, buffer, capacity, written);\n");
        }
        sb.Append("\t\tdefault: return ManagedStatus::InvalidArgument;\n");
        sb.Append("\t\t}\n\t}\n\n");

        sb.Append("\tManagedStatus SetComponentStringProperty(ManagedNativeEntity entity, int32_t typeID, int32_t propertyID, const char* utf8, int32_t length) {\n");
        sb.Append("\t\tECSWorld* world = ResolveWorld(entity);\n");
        sb.Append("\t\tconst Entity resolved = ResolveEntity(entity);\n");
        sb.Append("\t\tif (!world || !world->IsAlive(resolved)) { return ManagedStatus::InvalidEntityHandle; }\n");
        sb.Append("\t\tswitch (BindingIndexOf(typeID)) {\n");
        for (int i = 0; i < components.Count; ++i) {
            sb.Append($"\t\tcase {i}: return {components[i].ManagedType}_SetStr(*world, resolved, propertyID, utf8, length);\n");
        }
        sb.Append("\t\tdefault: return ManagedStatus::InvalidArgument;\n");
        sb.Append("\t\t}\n\t}\n\n");
    }

    // 組込みComponentの登録宣言を生成する
    internal static string EmitComponentRegistryHeader() {
        var sb = new StringBuilder();
        sb.Append(NativeBanner());
        sb.Append("#pragma once\n\n");
        sb.Append("namespace Engine {\n\n");
        sb.Append("\tclass ComponentTypeRegistry;\n\n");
        sb.Append("\t// ComponentManifestの固定ID順で組込みComponentを明示登録する\n");
        sb.Append("\tvoid RegisterBuiltinComponents(ComponentTypeRegistry& registry);\n\n");
        sb.Append("} // Engine\n");
        return sb.ToString();
    }

    // 固定番号に対応する型の登録を生成する
    internal static string EmitComponentRegistryCpp(List<ComponentModel> components) {
        var sb = new StringBuilder();
        sb.Append(NativeBanner());
        sb.Append("#include \"BuiltinComponentRegistry.generated.h\"\n\n");
        sb.Append("#include <Engine/Core/World/ECS/Components/Registry/ComponentTypeRegistry.h>\n");
        foreach (string header in components.Select(component => component.NativeHeader)
            .Distinct().OrderBy(header => header, StringComparer.Ordinal)) {
            sb.Append($"#include <{header}>\n");
        }
        sb.Append("\nvoid Engine::RegisterBuiltinComponents(ComponentTypeRegistry& registry) {\n\n");
        foreach (ComponentModel component in components) {
            sb.Append($"\tregistry.Register<{component.NativeType}>({component.ID}, \"{component.RegistryName}\");\n");
        }
        sb.Append("}\n");
        return sb.ToString();
    }

    // Nativeの接続関数表を生成する
    internal static string EmitNativeAPIFields(List<ABIFieldModel> fields, ulong fingerprint = 0) {
        var sb = new StringBuilder();
        sb.Append("// AUTO-GENERATED FROM ManagedNativeAPI.json\n");
        sb.Append($"\t\tinline static constexpr uint64_t kBindingFingerprint = 0x{fingerprint:x16}ull;\n");
        foreach (ABIFieldModel field in fields) {
            sb.Append($"\t\t{field.NativeType} {field.Name} = nullptr;\n");
        }
        return sb.ToString();
    }
}
