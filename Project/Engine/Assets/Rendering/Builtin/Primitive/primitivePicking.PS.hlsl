//============================================================================
//	include
//============================================================================
#include "../Common/brushPicking.hlsli"
#include "primitive.hlsli"

//============================================================================
//	main
//============================================================================
BrushPickingOutput main(VSOutput input) {

	return BuildBrushPickingOutput(uint4(
		input.entityIndex,
		input.entityGeneration,
		0u,
		1u), input.worldPos);
}
