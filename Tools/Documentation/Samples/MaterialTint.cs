using NEMEngine;

public sealed class MaterialTint : MonoBehaviour {

    void Start() {
        var material = GetComponent<Renderer>()?.material;
        if (material == null) return;

        material.color = new Color(0.2f, 0.8f, 1.0f, 1.0f);
    }
}
