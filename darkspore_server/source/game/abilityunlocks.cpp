// Include
#include "abilityunlocks.h"

#include <algorithm>

// Game
namespace Game::AbilityUnlocks {
	bool IsUnlocked(int32_t count, uint32_t index, uint32_t currentDeckIndex) {
		const auto signedIndex = static_cast<int32_t>(index);
		if (signedIndex < count) {
			return true;
		}
		// Only at exactly 5: the squad slots 6, 7 and 8 belong to deck places 0, 1 and 2.
		return count == 5 && signedIndex >= 6 && signedIndex <= 8 && signedIndex == 6 + static_cast<int32_t>(currentDeckIndex);
	}

	int32_t Next(int32_t count) {
		const int32_t next = count + 1;
		return next > 5 ? All : next;
	}

	bool HasBeaten(uint32_t chainProgression, uint32_t levelIndex) {
		return static_cast<int32_t>(chainProgression) >= static_cast<int32_t>(levelIndex);
	}

	int32_t Earned(uint32_t chainProgression) {
		if (HasBeaten(chainProgression, 2)) {
			return All;
		}
		return HasBeaten(chainProgression, 1) ? 5 : 3;
	}

	int32_t AtLevelStart(uint32_t levelIndex, uint32_t chainProgression) {
		switch (levelIndex) {
			case 1: return Earned(chainProgression);
			// Not below what 1-1 gives, so its one unlock opens every squad ability, as its blink shows.
			case 2: return std::max(Earned(chainProgression), 5);
			default: return All;
		}
	}

	int32_t StartCount(uint32_t levelIndex, uint32_t chainProgression, bool unlocksOn, bool encountersOn) {
		return unlocksOn && encountersOn ? AtLevelStart(levelIndex, chainProgression) : All;
	}
}
