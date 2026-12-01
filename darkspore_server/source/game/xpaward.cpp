
// Include
#include "xpaward.h"

#include "difficultytuning.h"
#include "xptable.h"

#include <algorithm>

// Game
namespace Game {
	uint32_t XpAward::SpanOfLevel(uint32_t expectedLevel) {
		const uint32_t level = std::clamp<uint32_t>(expectedLevel, 1, static_cast<uint32_t>(XpTable::levels));
		const uint32_t top = XpTable::table[level - 1];
		const uint32_t bottom = level >= 2 ? XpTable::table[level - 2] : 0;
		return top - bottom;
	}

	uint32_t XpAward::ForLevel(uint32_t difficulty, const DifficultyTuning& tuning) {
		const uint32_t expected = tuning.GetExpectedAvatarLevel(difficulty);
		if (expected == 0) {
			return 0;
		}
		return SpanOfLevel(expected);
	}

	XpAward::Result XpAward::Apply(uint32_t level, uint32_t xp, uint32_t gain) {
		Result result;
		const uint64_t total = static_cast<uint64_t>(xp) + gain;
		result.xp = static_cast<uint32_t>(std::min<uint64_t>(total, XpTable::maxClientXp));
		result.level = std::min<uint32_t>(std::max(level, XpTable::LevelForXp(result.xp)), XpTable::maxAccountLevel);
		return result;
	}
}
