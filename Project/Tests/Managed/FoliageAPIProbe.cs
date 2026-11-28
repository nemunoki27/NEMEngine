using NEMEngine;

namespace NEMTests.Scripts;

[ScriptTypeID("66da6750-6bfd-45f8-83cc-984c1ed68672")]
public sealed class FoliageAPIProbe : MonoBehaviour {

	[SerializeField, SerializedFieldID("45379ff1-231c-4136-8ebf-e2abaccf66c7")] private bool passed;
	[SerializeField, SerializedFieldID("cde780f5-f478-4936-a446-b574c3495214")] private string error = string.Empty;

	private void Start() {
		try {
			var motion = gameObject.AddComponent<FoliageMotion>();
			var renderer = gameObject.AddComponent<FoliageRenderer>();
			motion.WindMultiplier = 1.5f;
			motion.CollisionMask = 0x80000004u;
			motion.WindCollisionMask = 2u;
			motion.Push(Vector3.zero, new Vector3(1, 0, 0), 2, 0.7f);
			renderer.Push(Vector3.zero, new Vector3(0, 0, 1), 4, 1);
			renderer.ContactEnabled = false;
			passed = motion.Enabled && motion.Profile == null && motion.WindMultiplier == 1.5f &&
				motion.CollisionMask == 0x80000004u && motion.WindCollisionMask == 2u && !renderer.ContactEnabled;
		} catch (Exception exception) { error = exception.ToString(); }
	}
}
