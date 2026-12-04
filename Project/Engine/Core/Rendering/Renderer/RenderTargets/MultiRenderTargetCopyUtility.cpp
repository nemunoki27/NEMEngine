#include "MultiRenderTargetCopyUtility.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>

//============================================================================
//	MultiRenderTargetCopyUtility functions
//============================================================================
bool Engine::MultiRenderTargetCopy::CopyColor0Resource(
	GraphicsCore& graphicsCore, MultiRenderTarget* source, MultiRenderTarget* dest) {

	if (!source || !dest) {
		return false;
	}
	// blit失敗時のfallbackで、formatとサイズが完全一致するときだけresource copyできる
	RenderTexture2D* sourceColor = source->GetColorTexture(0);
	RenderTexture2D* destColor = dest->GetColorTexture(0);
	if (!sourceColor || !destColor || sourceColor->GetFormat() != destColor->GetFormat() ||
		sourceColor->GetRenderTarget().width != destColor->GetRenderTarget().width ||
		sourceColor->GetRenderTarget().height != destColor->GetRenderTarget().height) {
		return false;
	}
	// 同じ資源へCopyResourceを発行しない
	if (sourceColor->GetResource() == destColor->GetResource()) {
		return sourceColor->GetResource() != nullptr;
	}

	// copy元と先をそれぞれの状態へ遷移してからCopyResourceで丸ごと転送する
	auto* dxCommand = graphicsCore.GetDXObject().GetDxCommand();
	sourceColor->Transition(*dxCommand, D3D12_RESOURCE_STATE_COPY_SOURCE);
	destColor->Transition(*dxCommand, D3D12_RESOURCE_STATE_COPY_DEST);
	dxCommand->GetCommandList()->CopyResource(destColor->GetResource(), sourceColor->GetResource());
	return true;
}

bool Engine::MultiRenderTargetCopy::CopyColor0Region(
	GraphicsCore& graphicsCore, MultiRenderTarget* source, MultiRenderTarget* dest,
	uint32_t x, uint32_t y, uint32_t width, uint32_t height) {

	return CopyTextureRegion(graphicsCore, source ? source->GetColorTexture(0) : nullptr,
		dest ? dest->GetColorTexture(0) : nullptr, x, y, width, height);
}

bool Engine::MultiRenderTargetCopy::CopyTextureRegion(
	GraphicsCore& graphicsCore, RenderTexture2D* source, RenderTexture2D* dest,
	uint32_t x, uint32_t y, uint32_t width, uint32_t height) {

	if (!source || !dest || !source->GetResource() || !dest->GetResource() ||
		source->GetFormat() != dest->GetFormat() || !width || !height) return false;
	const auto& sourceTarget = source->GetRenderTarget();
	const auto& destTarget = dest->GetRenderTarget();
	if (sourceTarget.width < uint64_t(x) + width || sourceTarget.height < uint64_t(y) + height ||
		destTarget.width < uint64_t(x) + width || destTarget.height < uint64_t(y) + height) return false;
	if (source->GetResource() == dest->GetResource()) return true;

	auto& commands = *graphicsCore.GetDXObject().GetDxCommand();
	source->Transition(commands, D3D12_RESOURCE_STATE_COPY_SOURCE);
	dest->Transition(commands, D3D12_RESOURCE_STATE_COPY_DEST);
	const D3D12_TEXTURE_COPY_LOCATION from{source->GetResource(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {.SubresourceIndex = 0}};
	const D3D12_TEXTURE_COPY_LOCATION to{dest->GetResource(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {.SubresourceIndex = 0}};
	const D3D12_BOX rect{x, y, 0, x + width, y + height, 1};
	commands.GetCommandList()->CopyTextureRegion(&to, x, y, 0, &from, &rect);
	return true;
}
