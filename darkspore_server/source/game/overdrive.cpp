
// Include
#include "overdrive.h"

#include <algorithm>

// Game
namespace Game {
	bool OverdriveMeter::LockedAtStart(uint32_t chainProgression, bool unlocksOn, bool forcedOpen) {
		return unlocksOn && !forcedOpen && chainProgression < unlockLevelIndex;
	}

	bool OverdriveMeter::CanUse() const {
		return !locked && !active && energy >= fullEnergy;
	}

	bool OverdriveMeter::OnKill(float buildup) {
		if (active || energy >= fullEnergy) {
			return false;
		}
		const float gain = killGain * std::max(0.f, 1.f + buildup);
		if (gain <= 0.f) {
			return false;
		}
		energy = std::min(fullEnergy, energy + gain);
		return true;
	}

	bool OverdriveMeter::Start() {
		if (!CanUse()) {
			return false;
		}
		active = true;
		energy = fullEnergy;
		return true;
	}

	bool OverdriveMeter::Tick(float seconds, float duration) {
		if (!active) {
			return false;
		}
		const float length = baseSeconds * std::max(0.1f, 1.f + duration);
		energy -= fullEnergy * std::max(0.f, seconds) / length;
		if (energy > 0.f) {
			return false;
		}
		energy = 0.f;
		active = false;
		return true;
	}

	bool OverdriveMeter::End() {
		if (!active) {
			return false;
		}
		active = false;
		energy = 0.f;
		return true;
	}

	void OverdriveMeter::Unlock() {
		locked = false;
		energy = fullEnergy;
	}
}
