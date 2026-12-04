using NEMEngine;

namespace ComponentCheckSamples;

public sealed class InspectorExample : MonoBehaviour {

    [Tooltip("Example numeric field.")]
    public float speed = 1.25f;
    public bool showLabel = true;
    public string label = "Component Check";
}
