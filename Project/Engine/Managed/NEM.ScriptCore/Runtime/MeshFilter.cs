namespace NEMEngine;

public sealed partial class MeshFilter {

    public Mesh? sharedMesh {
        get => SharedMesh;
        set {
            SharedMesh = value;
            if (value != null) Procedural = false;
        }
    }
}
