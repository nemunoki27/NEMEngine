using NEMEngine;

namespace NEMTests.Scripts;

[ScriptTypeID("a1f589cb-c9be-4122-8c2b-2acc3dab4eab")]
public sealed class HexTilingAPIProbe : MonoBehaviour {

	[SerializeField, SerializedFieldID("5193fde1-8360-4618-a568-fbaa273448b0")] private bool passed;
	[SerializeField, SerializedFieldID("6a55be91-44d3-4b5a-a14d-365d0aea59f6")] private string error = string.Empty;

	private void Start() {

		try {
			var target = GameObject.Find("HexMesh") ?? throw new InvalidOperationException("検証用モデルがありません");
			var renderer = target.GetComponent<MeshRenderer>() ?? throw new InvalidOperationException("描画設定がありません");
			var shared = renderer.sharedMaterial ?? throw new InvalidOperationException("共通マテリアルがありません");
			var inherited = renderer.color;
			var tint = new Color4(0.25f, 0.5f, 1f, 0.75f);
			renderer.color = tint;
			if (renderer.colorMode != RendererColorMode.Override || !renderer.color.Equals(tint) || renderer.sharedMaterial?.assetID != shared.assetID)
				throw new InvalidOperationException("色設定が個別の上書きになっていません");
			renderer.colorMode = RendererColorMode.Multiply;
			renderer.color = tint;
			if (renderer.colorMode != RendererColorMode.Multiply || !renderer.color.Equals(tint))
				throw new InvalidOperationException("乗算色を設定できません");
			renderer.colorMode = RendererColorMode.Inherit;
			if (!renderer.color.Equals(inherited)) throw new InvalidOperationException("マテリアルの元の色に戻りません");
			var materials = renderer.materials;
			if (materials.Length != 2 || materials[0]?.assetID == materials[1]?.assetID)
				throw new InvalidOperationException("個別スロットを生成できません");
			renderer.materials = [materials[1], materials[0]];
			if (renderer.sharedMaterial?.assetID != shared.assetID || renderer.sharedMaterials[0]?.assetID != materials[1]?.assetID)
				throw new InvalidOperationException("共通マテリアルが個別スロットと混在しています");
			var slot = renderer.GetSubMeshes()[1];
			slot.surfaceMode = MaterialSurfaceMode.Masked;
			slot.alphaCutoff = 0.25f;
			var block = new MaterialPropertyBlock();
			block.SetFloat("roughness", 0.8f);
			renderer.SetPropertyBlock(block);
			block.SetFloat("roughness", 0.7f);
			block.SetFloat("metallic", 0.6f);
			renderer.SetPropertyBlock(block);
			block.SetFloat("roughness", 0.8f);
			renderer.SetPropertyBlock(block);
			renderer.GetPropertyBlock(block);
			if (block.GetFloat("roughness") != 0.8f || block.GetFloat("metallic") != 0.6f)
				throw new InvalidOperationException("既存の上書きを更新できません");
			block.Clear();
			block.SetFloat("roughness", 0.2f);
			renderer.SetPropertyBlock(block, 1);
			renderer.SetSubMesh(1, slot);
			slot = renderer.GetSubMeshes()[1];
			if (slot.surfaceMode != MaterialSurfaceMode.Masked || slot.alphaCutoff != 0.25f ||
				slot.sourceSubMeshIndex != 7 || slot.sourcePivot != new Vector3(1, 2, 3) || slot.sourceSurfaceMode != MaterialSurfaceMode.Opaque)
				throw new InvalidOperationException("サブメッシュの表面設定が一致しません");
			renderer.GetPropertyBlock(block, 1);
			if (block.GetFloat("roughness") != 0.2f) throw new InvalidOperationException("個別の上書きが失われました");
			renderer.SetPropertyBlock(null, 1);
			renderer.GetPropertyBlock(block);
			if (block.GetFloat("roughness") != 0.8f) throw new InvalidOperationException("全体の上書きが失われました");

			var surface = GameObject.Find("Surface")!.AddComponent<MeshRenderer>();
			surface.materials = [shared];
			var first = surface.GetSubMeshes()[0];
			first.name = "Pending";
			surface.SetSubMesh(0, first);
			var pendingTiling = surface.gameObject.AddComponent<HexTiling>();
			pendingTiling.SetSubMeshEnabled(0, false);
			if (pendingTiling.IsSubMeshEnabled(0)) throw new InvalidOperationException("追加予約中のSurfaceを除外できません");
			if (surface.sharedMaterial?.assetID != shared.assetID || surface.GetSubMeshes()[0].name != "Pending")
				throw new InvalidOperationException("追加予約中のサブメッシュを編集できません");
			gameObject.AddComponent<ParticlePaintReceiver>().Clear();

			var decal = gameObject.AddComponent<DecalProjector>();
			decal.fadeFactor = 0.35f;
			block.Clear();
			block.SetFloat("opacity", 0.5f);
			block.SetInt("signed", -17);
			block.SetUInt("unsigned", uint.MaxValue);
			block.SetBool("enabled", true);
			block.SetVector("uv", new Vector2(2, 3));
			block.SetVector("offset", new Vector3(4, 5, 6));
			block.SetVector("vector", new Vector4(7, 8, 9, 10));
			block.SetColor("色", tint);
			block.SetTexture("map", null);
			for (int index = 0; index < 32; ++index) block.SetFloat("test" + index, index);
			decal.SetPropertyBlock(block);
			block.Clear();
			decal.GetPropertyBlock(block);
			if (block.GetFloat("test31") != 31f) throw new InvalidOperationException("一括転送した値を取得できません");
			if (block.GetInt("signed") != -17 || block.GetUInt("unsigned") != uint.MaxValue || !block.GetBool("enabled") ||
				block.GetVector("uv").y != 3 || block.GetVector("offset").z != 6 || block.GetVector("vector").w != 10 ||
				!block.GetColor("色").Equals(tint) || block.GetTexture("map") != null)
				throw new InvalidOperationException("マテリアルの転送で値が変化しました");
			decal.SetPropertyBlock(null);
			decal.GetPropertyBlock(block);
			if (!block.isEmpty || decal.fadeFactor != 0.35f) throw new InvalidOperationException("デカールの元の設定が失われました");
			try {
				decal.sortingLayerID = 1;
				throw new InvalidOperationException("未対応のレイヤー設定が受理されました");
			} catch (NotSupportedException) { }
			var tiling = target.AddComponent<HexTiling>();
			tiling.Enabled = false;
			tiling.TileSize = 2.5f;
			tiling.RandomRotation = 90;
			tiling.Seed = -15;
			tiling.SetSubMeshEnabled(1, false);
			if (tiling.Enabled || tiling.TileSize != 2.5f || tiling.RandomRotation != 90 || tiling.Seed != -15 ||
				!tiling.IsSubMeshEnabled(0) || tiling.IsSubMeshEnabled(1)) throw new InvalidOperationException("設定を反映できません");
			tiling.SetSubMeshEnabled(1, true);
			tiling.Enabled = true;
			passed = tiling.IsSubMeshEnabled(1) && tiling.Enabled;
		} catch (Exception ex) {
			error = ex.ToString();
		}
	}
}
