// Include
#include "campaignrun.h"
#include "chainlevels.h"

#include <algorithm>

// Game
namespace Game::CampaignRun {
	uint8_t ClampWon(uint32_t won) {
		return static_cast<uint8_t>(std::min<uint32_t>(won, maxWon));
	}

	std::optional<uint32_t> NextIndex(uint32_t index) {
		if (index == 0 || index >= ChainLevels::maxIndex) {
			return std::nullopt;
		}
		return index + 1;
	}

	bool IsFirstVisit(uint32_t index, const std::vector<uint32_t>& progressions) {
		return std::ranges::any_of(progressions, [index](uint32_t progression) { return progression < index; });
	}

	bool ContinueAllowed(uint32_t current, std::optional<uint32_t> next, bool prepared, bool acrossTiers) {
		if (!next || !prepared) {
			return false;
		}
		return acrossTiers || ChainLevels::Tier(current) == ChainLevels::Tier(*next);
	}

	uint32_t ChainCap(bool continueAllowed, bool unlimited, uint32_t fuelTanks) {
		if (!continueAllowed) {
			return 0;
		}
		return unlimited ? 5 : std::min<uint32_t>(fuelTanks, 5);
	}
}
