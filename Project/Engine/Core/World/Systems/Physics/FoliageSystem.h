#pragma once

#include <Engine/Core/World/ECS/Systems/Core/ISystem.h>

namespace Engine {

	// 風場と接触による植生の変形をワールドごとに更新する
	class FoliageSystem : public ISystem {
	public:
		FoliageSystem();
		~FoliageSystem() override;
		void Update(ECSWorld& world, SystemContext& context) override;
		const char* GetName() const override { return "FoliageSystem"; }

	private:
		struct State;
		std::unique_ptr<State> state_;
	};
}
