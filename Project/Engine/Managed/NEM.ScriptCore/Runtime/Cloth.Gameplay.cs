using System.Text.Json.Nodes;

namespace NEMEngine;

public sealed partial class Cloth {

	public void Reset() => ComponentSettingsTransfer.Apply(native, componentTypeID, new JsonObject { ["reset"] = true });
}
