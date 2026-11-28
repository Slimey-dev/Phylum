
// Include
#include "npcscaling.h"
#include "difficultytuning.h"

#include <cmath>

// Game
namespace Game {
	namespace {
		// 0x9ce960 and 0x9ce9b0: the table's row for 1 to 4 players, else the default.
		float PlayerRow(const std::array<float, 4>& table, uint32_t playerCount, float outside) {
			return playerCount >= 1 && playerCount <= table.size() ? table[playerCount - 1] : outside;
		}
	}

	float NpcScaling::HealthMultiplier(const DifficultyTuning& tuning, uint32_t levelIndex, uint32_t starLevel) {
		if (levelIndex == 0) {
			return 1.f;
		}
		return tuning.GetHealthIncrease(levelIndex) * std::pow(tuning.GetStarModeHealthMult(), static_cast<float>(starLevel));
	}

	float NpcScaling::MaxHealth(const DifficultyTuning& tuning, float classHealth, uint32_t levelIndex, uint32_t starLevel,
		uint32_t playerCount, float playerCountHealthScale
	) {
		const float players = 1.f + PlayerRow(playerHealth, playerCount, 0.f) * playerCountHealthScale;
		return classHealth * players * HealthMultiplier(tuning, levelIndex, starLevel);
	}

	float NpcScaling::DamageMultiplier(const DifficultyTuning& tuning, uint32_t levelIndex, uint32_t starLevel) {
		if (levelIndex == 0) {
			return 1.f;
		}
		return tuning.GetDamageIncrease(levelIndex) * std::pow(tuning.GetStarModeDamageMult(), static_cast<float>(starLevel));
	}

	float NpcScaling::HealPlayerFactor(uint32_t playerCount) {
		return PlayerRow(playerHeal, playerCount, 1.f);
	}

	uint8_t NpcScaling::SourcePlayerIndex(bool playerControlled, uint8_t ownIndex, bool isPet, std::optional<uint8_t> ownerIndex) {
		if (playerControlled) {
			return ownIndex;
		}
		if (isPet && ownerIndex) {
			return *ownerIndex;
		}
		return 0xFF;
	}

	bool NpcScaling::ScalesHit(uint8_t sourcePlayerIndex, Descriptors descriptors) {
		const auto flags = static_cast<uint32_t>(descriptors);
		return sourcePlayerIndex == 0xFF && (flags & static_cast<uint32_t>(Descriptors::IgnoreDifficulty)) == 0;
	}
}
