// Include
#include "squadstate.h"

// Game
namespace Game {
	float SquadState::HealthOf(uint32_t slot) const {
		if (slot >= slots) {
			return 0.f;
		}
		if (slot == deployedSlot) {
			// 0x9c23f0 skips a deployed slot whose object is gone; 0x9c2b30 reads the object anyway.
			return deployedExists ? deployedHealth : 0.f;
		}
		return heroes[slot].health;
	}

	uint32_t SquadState::LivingHeroes() const {
		uint32_t living = 0;
		for (uint32_t slot = 0; slot < slots; ++slot) {
			if (HealthOf(slot) > 0.f) {
				++living;
			}
		}
		return living;
	}

	bool SquadState::DeployedIsDead() const {
		return HealthOf(deployedSlot) <= 0.f;
	}

	SwapAnswer SquadState::Admit(uint32_t slot, uint64_t nowMs) const {
		if (slot >= squadSize) {
			return SwapAnswer::NotInSquad;
		}
		if (slot >= slots || HealthOf(slot) <= 0.f) {
			return SwapAnswer::Perished;
		}
		// Read from the deployed hero, so a dead one with SwapDisabled still refuses.
		if (deployedExists && deployedSwapDisabled) {
			return SwapAnswer::SwapDisabled;
		}
		if (deployedExists && deployedSilenced) {
			return SwapAnswer::Silenced;
		}
		if (heroes[slot].deployDeadlineMs > nowMs) {
			return SwapAnswer::Cooldown;
		}
		if (!heroes[slot].present || slot == deployedSlot) {
			return SwapAnswer::Unavailable;
		}
		return SwapAnswer::Allowed;
	}

	uint32_t SquadState::FirstLivingReserve() const {
		for (uint32_t slot = 0; slot < slots && slot < squadSize; ++slot) {
			if (slot != deployedSlot && heroes[slot].present && HealthOf(slot) > 0.f) {
				return slot;
			}
		}
		return slots;
	}

	uint32_t SquadState::FirstDeadHero() const {
		for (uint32_t slot = 0; slot < slots && slot < squadSize; ++slot) {
			if (heroes[slot].present && HealthOf(slot) <= 0.f) {
				return slot;
			}
		}
		return slots;
	}
}
