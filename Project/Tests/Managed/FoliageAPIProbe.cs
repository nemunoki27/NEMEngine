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
			int layer = renderer.AddLayer(new AssetGUID(1, 2));
			int index = renderer.AddInstance(layer, new(Vector3.zero, Quaternion.identity));
			renderer.SetInstance(layer, index, new(new Vector3(1, 2, 3), Quaternion.identity, 2));
			if (renderer.GetInstanceCount(layer) != 1 || renderer.GetInstance(layer, index).scale != 2 ||
				renderer.GetLayer(layer) != new AssetGUID(1, 2)) throw new InvalidOperationException("植生の更新に失敗しました");
			renderer.RemoveInstance(layer, index);
			renderer.RemoveLayer(layer);
			if (renderer.layerCount != 0) throw new InvalidOperationException("植生の削除に失敗しました");

			var paint = GameObject.Find("Surface")!.GetComponent<MaterialPaint>()!;
			var settings = paint.GetLayers()[0];
			settings.heightContrast = 3f;
			settings.heightBlend = true;
			settings.visible = false;
			paint.SetLayer(0, settings);
			var result = paint.GetLayers()[0];
			if (result.visible || !result.heightBlend || result.heightContrast != 3 || result.channel != 2)
				throw new InvalidOperationException("ペイントレイヤーが一致しません");
			passed = motion.Enabled && motion.Profile == null && motion.WindMultiplier == 1.5f &&
				motion.CollisionMask == 0x80000004u && motion.WindCollisionMask == 2u && !renderer.ContactEnabled;
		} catch (Exception exception) { error = exception.ToString(); }
	}
}
