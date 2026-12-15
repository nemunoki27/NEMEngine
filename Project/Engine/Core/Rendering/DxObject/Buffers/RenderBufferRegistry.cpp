#include "RenderBufferRegistry.h"

// c++
#include <atomic>

//============================================================================
//	RenderBufferRegistry classMethods
//============================================================================
void Engine::RenderBufferRegistry::Register(const RegisteredRenderBuffer& entry) {

	const auto [found, inserted] = aliasTable_.try_emplace(entry.alias, entries_.size());
	if (!inserted) {
		entries_[found->second] = entry;
		return;
	}
	entries_.push_back(entry);
	// 同じアドレスに作り直したレジストリも別の世代にする
	static std::atomic<uint64_t> nextRevision{ 1 };
	layoutRevision_ = nextRevision.fetch_add(1, std::memory_order_relaxed);
}

void Engine::RenderBufferRegistry::Clear() {

	entries_.clear();
	aliasTable_.clear();
	layoutRevision_ = 0;
}

const Engine::RegisteredRenderBuffer* Engine::RenderBufferRegistry::Find(const std::string& alias) const {

	auto found = aliasTable_.find(alias);
	if (found == aliasTable_.end()) {
		return nullptr;
	}
	return &entries_[found->second];
}
