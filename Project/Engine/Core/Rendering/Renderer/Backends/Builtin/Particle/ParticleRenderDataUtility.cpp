#include "ParticleRenderDataUtility.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Materials/MaterialParameterBufferBuilder.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLayout.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <algorithm>
#include <array>
#include <cstring>

//============================================================================
//	ParticleRenderDataUtility functions
//============================================================================
Engine::ParticleCustomParameterLayout Engine::BuildParticleCustomParameterLayout(
	const ShaderReflectionInfo& reflection, const MaterialAsset& material, const MaterialParameterSet& instance,
	const MaterialParameterBufferBuilder::TextureResolver& resolveTexture) {

	ParticleCustomParameterLayout layout{};
	if (!material.usesGraphParameters && !material.shaderGraph) {
		layout.materialColor = ResolveRendererBaseColor(material.parameters, instance);
	}
	const ShaderStructuredBufferInfo* buffer = FindStructuredBuffer(reflection, MaterialParameterCBuffer::kParticle);
	if (!buffer || buffer->stride == 0) {
		return layout;
	}
	layout.stride = buffer->stride;
	for (const ShaderConstantBufferVariable& variable : buffer->variables) {
		const bool supported = variable.valueType == D3D_SVT_FLOAT ||
			variable.valueType == D3D_SVT_INT || variable.valueType == D3D_SVT_UINT ||
			variable.valueType == D3D_SVT_BOOL;
		// 個別指定がある項目はPhaseの寿命曲線で上書きしない
		if (supported && variable.offset < layout.stride && (instance.empty() || !MaterialParameterLookup::Find(
			instance, variable.parameterID, variable.semantic, variable.name, &material.parameters))) {
			layout.variables.emplace_back(variable);
		}
	}
	layout.defaultData.resize((std::max)(layout.stride, 16u), 0);
	if (!material.parameters.empty() || !instance.empty()) {
		MaterialParameterLayout parameterLayout{};
		const auto retainTexture = [&](MaterialParameterSemantic semantic, const AssetID& id) {

			auto result = resolveTexture ? resolveTexture(semantic, id) : MaterialParameterBufferBuilder::TextureResolveResult{};
			if (result.ownership) layout.textureOwnerships.push_back(result.ownership);
			return result;
		};
		parameterLayout.Build(reflection, MaterialParameterCBuffer::kParticle);
		MaterialParameterBufferBuilder::BuildElementInto(
			layout.defaultData, material.parameters, instance, parameterLayout,
			retainTexture);
	}
	layout.defaultData.resize(layout.stride);
	return layout;
}

void Engine::WriteParticleCustomParameter(std::span<uint8_t> data,
	const ShaderConstantBufferVariable& variable, const Vector4& value) {

	const uint32_t componentCount = GetVariableComponentCount(variable);
	const uint32_t writeSize = (std::min)(componentCount * static_cast<uint32_t>(sizeof(float)), variable.size);
	if (writeSize == 0 || variable.offset > data.size() || writeSize > data.size() - variable.offset) {
		return;
	}
	const float values[4] = { value.x, value.y, value.z, value.w };
	if (variable.valueType == D3D_SVT_FLOAT) {
		std::memcpy(data.data() + variable.offset, values, writeSize);
		return;
	}
	if (variable.valueType == D3D_SVT_INT) {
		const int32_t converted[4] = {
			static_cast<int32_t>(value.x), static_cast<int32_t>(value.y),
			static_cast<int32_t>(value.z), static_cast<int32_t>(value.w),
		};
		std::memcpy(data.data() + variable.offset, converted, writeSize);
		return;
	}
	const std::array<uint32_t, 4> converted = variable.valueType == D3D_SVT_BOOL ?
		std::array<uint32_t, 4>{
			value.x != 0.0f ? 1u : 0u, value.y != 0.0f ? 1u : 0u,
			value.z != 0.0f ? 1u : 0u, value.w != 0.0f ? 1u : 0u,
		} :
		std::array<uint32_t, 4>{
			static_cast<uint32_t>((std::max)(value.x, 0.0f)),
			static_cast<uint32_t>((std::max)(value.y, 0.0f)),
			static_cast<uint32_t>((std::max)(value.z, 0.0f)),
			static_cast<uint32_t>((std::max)(value.w, 0.0f)),
		};
	std::memcpy(data.data() + variable.offset, converted.data(), writeSize);
}

const Engine::ParticleEmitterRuntime* Engine::ResolveParticleRenderEmitter(
	const RenderItem& item, const ParticleRenderPayload& payload) {

	if (payload.source != ParticleRenderSource::Emitter || !item.world) {
		return nullptr;
	}
	// 表示の参照時は実行Storageを作成しない
	const ECSWorld& world = *item.world;
	const ParticleSystemRuntimeData* runtime = TryGetParticleSystemRuntime(world, item.entity);
	if (!runtime) {
		return nullptr;
	}
	const auto* handle = world.TryGetComponent<ParticleSystemRuntimeComponent>(item.entity);
	if (!handle || handle->handle.index != payload.runtimeIndex ||
		handle->handle.generation != payload.runtimeGeneration || !runtime->instance.definition) return nullptr;
	return &runtime->instance.emitter;
}
