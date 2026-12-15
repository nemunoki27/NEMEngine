using NEMEngine;

namespace NEMTests.Scripts;

[ScriptTypeID("08413d5b-d32d-4b30-acae-05a8dffb4438")]
public sealed class BeamAPIProbe : MonoBehaviour {

	[SerializeField, SerializedFieldID("06480fab-cb1d-4a63-9951-749fcd294058")] private bool passed;
	[SerializeField, SerializedFieldID("475d100d-755d-45b0-b4b0-b05421caf70f")] private string error = string.Empty;

	private void Start() {

		try {
			var parent = GameObject.Find("MatrixParent")!.transform;
			var child = GameObject.Find("MatrixChild")!.transform;
			parent.localScale = new Vector3(-2, 3, 1);
			child.localEulerAngles = new Vector3(0, 0, 45);
			child.dimension = Dimension.Type2D;
			child.SetAsLastSibling();
			var point = new Vector3(1, 2, 0);
			var expected = (child.localRotation * point) * parent.localScale;
			if (child.GetSiblingIndex() != 1 || child.dimension != Dimension.Type2D ||
				Vector3.Magnitude(child.TransformPoint(point) - expected) > 0.0001f ||
				Vector3.Magnitude(child.InverseTransformPoint(expected) - point) > 0.0001f)
				throw new InvalidOperationException("親の非均一スケールと子の回転が反映されません");
			child.SetAsFirstSibling();
			if (parent.GetChild(0) != child) throw new InvalidOperationException("兄弟順が一致しません");

			var beam = gameObject.AddComponent<BeamRenderer>();
			var target = GameObject.Find("RuntimeTarget") ?? throw new InvalidOperationException("追従先がありません");
			var wall = GameObject.Find("BeamWall") ?? throw new InvalidOperationException("壁がありません");

			var other = target.GetComponent<Renderer>() ?? throw new InvalidOperationException("Rendererがありません");
			var shared = other.sharedMaterial ?? throw new InvalidOperationException("共通マテリアルがありません");
			var instance = beam.material ?? throw new InvalidOperationException("個別マテリアルを生成できません");
			foreach (var (name, color) in new[] { ("startColor", Color4.red), ("targetColor", Color4.blue), ("emissiveColor", Color4.green) }) {
				int id = Shader.PropertyToID(name);
				var previous = shared.GetColor(id);
				instance.SetColor(id, color);
				if (instance.GetColor(id).Equals(previous) || !shared.GetColor(id).Equals(previous))
					throw new InvalidOperationException(name + "の変更が個別マテリアルに閉じていません");
			}
			instance.SetFloat("emissiveIntensity", 2.5f);
			if (instance.GetFloat("emissiveIntensity") != 2.5f || shared.GetFloat("emissiveIntensity") == 2.5f)
				throw new InvalidOperationException("発光強度を個別に変更できません");
			var block = new MaterialPropertyBlock();
			block.SetFloat("emissiveIntensity", 4.0f);
			beam.SetPropertyBlock(block);
			block.Clear();
			beam.GetPropertyBlock(block);
			if (block.GetFloat("emissiveIntensity") != 4.0f || instance.GetFloat("emissiveIntensity") != 2.5f)
				throw new InvalidOperationException("Property Blockを取得できません");
			beam.SetPropertyBlock(null);
			beam.GetPropertyBlock(block);
			if (!block.isEmpty) throw new InvalidOperationException("Property Blockを解除できません");

			// 保存用IDのないオブジェクトも端点と経由点に使う
			beam.Start = BeamEndpoint.Local(Vector3.zero);
			beam.End = BeamEndpoint.OnObject(target, new Vector3(8, 0, 0));
			beam.AddWaypoint(BeamEndpoint.World(new Vector3(2, 0, 0)));
			beam.AddWaypoint(beam.End);
			beam.MoveWaypoint(1, 0);
			beam.Width = 0.25f;
			if (beam.Width != 0.25f || beam.WaypointCount != 2 || beam.GetWaypoint(0).Object != target || beam.End.Object != target)
				throw new InvalidOperationException("設定変更で追従先が失われました");
			beam.RemoveWaypoint(0);
			beam.SetWaypoint(0, BeamEndpoint.World(new Vector3(1, 0, 0)));

			// 2番目の区間で球の手前の面に当たる
			beam.StopOnHit = true;
			beam.Play();
			if (!beam.IsPlaying || !beam.TryGetHit(out var hit, out int segment) || segment != 1 ||
				hit.gameObject != wall || hit.point != new Vector3(3.5f, 0, 0) || hit.normal != new Vector3(-1, 0, 0))
				throw new InvalidOperationException("ビームの命中位置、法線、区間が一致しません");
			beam.Stop();
			if (beam.IsPlaying || beam.TryGetHit(out _, out _)) throw new InvalidOperationException("停止後も命中情報が残っています");
			var trail = gameObject.AddComponent<TrailRenderer>();
			var appearance = trail.GetAppearance();
			appearance.WidthCurve.Clear();
			for (int i = 0; i < 128; ++i) appearance.WidthCurve.AddKey(i / 127f, i);
			trail.Width = 0.25f;
			trail.SetAppearance(appearance);
			if (trail.Width != 0.25f || trail.GetAppearance().WidthCurve.keys.Count != 128)
				throw new InvalidOperationException("カーブ変更で軌跡の設定が変化しました");

			var motion = gameObject.AddComponent<MotionAnimation>();
			motion.SetSettings(new MotionAnimationSettings { Duration = 1, Speed = 0 });
			motion.Seek(0.5);
			if (motion.GetState().Time < 0 || motion.ConsumeEvents().Segments.Length != 0)
				throw new InvalidOperationException("移動の初期状態が一致しません");
			passed = true;
		} catch (Exception exception) { error = exception.ToString(); }
	}
}
