using Matrix4x4 = System.Numerics.Matrix4x4;

namespace NEMEngine;

// Transform 操作の基準空間。Self は自身の回転(ローカル軸)、World はワールド軸。
public enum Space {

    Self,
    World
}

public sealed partial class UVTransform {

    public Matrix4x4 UVMatrix => Transform.ReadMatrix(native, componentTypeID, 0);
}

// Transform facade。owner GameObject の opaque handle だけを持ち、native Transform pointer は保持しない。
public sealed class Transform : Component, IComponentRef<Transform> {

    internal Transform(GameObject gameObject) {
        this.gameObject = gameObject;
    }

    public static int componentTypeID => 32;
    public static Transform FromEntity(GameObject gameObject) => new(gameObject);

    public Vector3 position {

        // world positionは現在のlocal値と親の継承設定から取得し、書き込み時は同じ親Transformでlocalへ変換される
        get => NativeTransformAPI.ReadPosition(native);
        set => NativeTransformAPI.WritePosition(native, value);
    }

    public Vector3 localPosition {

        // local SRTはTransformComponentの値を直接読み書きする
        get => NativeTransformAPI.ReadLocalPosition(native);
        set => NativeTransformAPI.WriteLocalPosition(native, value);
    }

    public Vector3 localScale {
        get => NativeTransformAPI.ReadLocalScale(native);
        set => NativeTransformAPI.WriteLocalScale(native, value);
    }

    public Quaternion localRotation {
        get => NativeTransformAPI.ReadLocalRotation(native);
        set => NativeTransformAPI.WriteLocalRotation(native, value);
    }

    // world回転。親階層の継承設定を反映し、setも同じ親回転でlocalへ変換される
    public Quaternion rotation {
        get => NativeTransformAPI.ReadRotation(native);
        set => NativeTransformAPI.WriteRotation(native, value);
    }

    // ワールド回転をZXYの角度で扱う
    public Vector3 eulerAngles {
        get => rotation.eulerAngles;
        set => rotation = Quaternion.Euler(value);
    }

    // ローカル回転をZXYの角度で扱う
    public Vector3 localEulerAngles {
        get => localRotation.eulerAngles;
        set => localRotation = Quaternion.Euler(value);
    }

    // world(lossy) scale。親階層の継承設定を反映した成分積の近似値（読み取り専用）
    public Vector3 lossyScale => NativeTransformAPI.ReadLossyScale(native);

    // 親(エンティティ階層 / スキンメッシュのジョイント)追従で回転を無視するか。座標は常に追従する
    public bool ignoreParentRotation {
        get => NativeTransformAPI.ReadIgnoreParentRotation(native);
        set => NativeTransformAPI.WriteIgnoreParentRotation(native, value);
    }

    // 親追従でスケールを無視するか
    public bool ignoreParentScale {
        get => NativeTransformAPI.ReadIgnoreParentScale(native);
        set => NativeTransformAPI.WriteIgnoreParentScale(native, value);
    }

    // world 回転を基準にした各方向ベクトル
    public Vector3 forward => rotation * Vector3.forward;
    public Vector3 right => rotation * Vector3.right;
    public Vector3 up => rotation * Vector3.up;

    public Transform? parent {
        get {
            GameObject? parentEntity = gameObject.parent;
            return parentEntity != null ? parentEntity.transform : null;
        }
        set => SetParent(value);
    }

    // 親の変更後もworld座標を保つか指定する
    public void SetParent(Transform? parent, bool worldPositionStays = true) {
        NativeEntityAPI.ReparentKeepWorld(native, parent is null ? NativeEntity.Null : parent.native, worldPositionStays);
    }

    // 子の数。firstChild / nextSibling を辿って数える（hierarchy は native 側が一貫管理）
    public int childCount {
        get {
            int count = 0;
            for (GameObject? child = gameObject.firstChild; child != null; child = child.nextSibling) {
                ++count;
            }
            return count;
        }
    }

    // 指定した子を取得し、範囲外は呼出し元へ返す
    public Transform GetChild(int index) {
        if (index < 0) {
            throw new ArgumentOutOfRangeException(nameof(index));
        }
        int current = 0;
        for (GameObject? child = gameObject.firstChild; child != null; child = child.nextSibling) {
            if (current == index) {
                return child.transform;
            }
            ++current;
        }
        throw new ArgumentOutOfRangeException(nameof(index));
    }

    // translation 分だけ移動する。Space.Self は自身の回転を掛けたローカル軸方向、Space.World はワールド軸方向。
    public void Translate(Vector3 translation, Space space = Space.Self) {
        if (space == Space.Self) {
            // 自身の world 回転でローカル軸へ写してから world position へ加算する
            position += rotation * translation;
        } else {
            position += translation;
        }
    }

    // オイラー角(度)で回転を加える。Space.Self はローカル回転へ後乗算、Space.World はワールド回転へ前乗算。
    public void Rotate(Vector3 eulerAngles, Space space = Space.Self) {
        Rotate(Quaternion.FromEulerDegrees(eulerAngles), space);
    }

    // クォータニオンで回転を加える。Unity と同じく Self は localRotation*delta、World は delta*rotation。
    public void Rotate(Quaternion rotation, Space space = Space.Self) {
        if (space == Space.Self) {
            localRotation = Quaternion.Normalize(localRotation * rotation);
        } else {
            this.rotation = Quaternion.Normalize(rotation * this.rotation);
        }
    }

    // target を向く world 回転を設定する。target が現在位置とほぼ同じなら何もしない（ゼロ長 direction 対策）。
    public void LookAt(Vector3 target) {
        Vector3 direction = target - position;
        if (Vector3.Magnitude(direction) <= 1.0e-6f) {
            return;
        }
        rotation = Quaternion.LookRotation(Vector3.Normalize(direction), new Vector3(0.0f, 1.0f, 0.0f));
    }


    public unsafe Dimension dimension {
        get => (Dimension)NativeAPI.TransformDimension(native, -1);
        set {
            if (!Enum.IsDefined(value)) throw new ArgumentOutOfRangeException(nameof(value));
            if (NativeAPI.TransformDimension(native, (int)value) < 0) throw new MissingReferenceException("Transformがありません");
        }
    }

    public unsafe int GetSiblingIndex() => NativeAPI.SiblingIndex(native, -1);
    public unsafe void SetSiblingIndex(int index) {
        if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
        if (NativeAPI.SiblingIndex(native, index) < 0) throw new InvalidOperationException("Hierarchyがありません");
    }
    public void SetAsFirstSibling() => SetSiblingIndex(0);
    public void SetAsLastSibling() => SetSiblingIndex(int.MaxValue);

    internal static unsafe Matrix4x4 ReadMatrix(NativeEntity entity, int type, int index) {
        Matrix4x4 matrix = default;
        if (NativeAPI.ReadComponentMatrix == null) throw new NotSupportedException("行列APIが接続されていません");
        if (NativeAPI.ReadComponentMatrix(entity, type, index, &matrix.M11) == 0)
            throw new InvalidOperationException("行列を取得できません");
        return matrix;
    }

    public Matrix4x4 localToWorldMatrix => ReadMatrix(native, componentTypeID, 0);
    public Matrix4x4 worldToLocalMatrix => Matrix4x4.Invert(localToWorldMatrix, out var inverse) ? inverse : default;

    // 親の非均一な拡縮で生じるせん断も含めて変換する
    private static Vector3 MultiplyPoint(Vector3 point, Matrix4x4 matrix) {
        var result = System.Numerics.Vector3.Transform(new(point.x, point.y, point.z), matrix);
        return new(result.X, result.Y, result.Z);
    }

    public Vector3 TransformPoint(Vector3 point) => MultiplyPoint(point, localToWorldMatrix);
    public Vector3 InverseTransformPoint(Vector3 point) => MultiplyPoint(point, worldToLocalMatrix);

    // direction を world 回転で写す（位置・scale の影響は受けない）。
    public Vector3 TransformDirection(Vector3 direction) {
        return rotation * direction;
    }

    // world direction をローカル空間へ戻す。
    public Vector3 InverseTransformDirection(Vector3 direction) {
        return Quaternion.Inverse(rotation) * direction;
    }

    // world position と world rotation を一括設定する（個別 setter と同じ内部実装へ委譲）。
    public void SetPositionAndRotation(Vector3 position, Quaternion rotation) {
        this.position = position;
        this.rotation = rotation;
    }

}
