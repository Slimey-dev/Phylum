
#ifndef _GAME_NPCSCALING_HEADER
#define _GAME_NPCSCALING_HEADER

// Include
#include "attributes.h"

#include <array>
#include <cstdint>
#include <optional>

// Game
namespace Game {
	class DifficultyTuning;

	// NpcScaling
	// How an enemy's health and output grow with the level (docs/damage.md, "Enemy scaling").
	// The level index is the chain's (1 is 1-1), the one the client gets in GamePrepareForStart and
	// GameStart and keeps at game+8, capped at 72 (0x9bd4f0).
	class NpcScaling {
		public:
			// Player count tables from the client's prop file (group and instance 0x3b01d7f6 in
			// ServerData.package): 0xe9eb96d1 for health, 0xdd13d570 for heals.
			static constexpr std::array<float, 4> playerHealth { 0.f, 1.f, 2.f, 3.f };
			static constexpr std::array<float, 4> playerHeal { 1.f, 1.4f, 1.8f, 2.2f };

			// HealthPercentIncrease x StarModeHealthMult ^ star (0x9e2430, which scripts get as
			// nAttribute.GetHealthMultiplierForDifficulty). Level index 0 gives 1 (INFERRED: the
			// client's unsigned index would take the last row there).
			static float HealthMultiplier(const DifficultyTuning& tuning, uint32_t levelIndex, uint32_t starLevel);

			// An NPC's max health (0x9e2d20): class health x (1 + the player count's health x the
			// class's playerCountHealthScale) x HealthMultiplier.
			static float MaxHealth(const DifficultyTuning& tuning, float classHealth, uint32_t levelIndex, uint32_t starLevel,
				uint32_t playerCount, float playerCountHealthScale);

			// DamagePercentIncrease x StarModeDamageMult ^ star (0x9e5a20). Level index 0 gives 1, as
			// there.
			static float DamageMultiplier(const DifficultyTuning& tuning, uint32_t levelIndex, uint32_t starLevel);

			// The heal table's value for this many players (0x9ce9b0), 1 outside it.
			static float HealPlayerFactor(uint32_t playerCount);

			// The player an object's snapshot counts for (0x9e3140, the snapshot's +0x10): its own
			// index if a player controls it (0x9e4970); else, for a pet class (NonPlayerClass.playerPet,
			// 0x9e4ac0) with an owner, the owner's index; else 0xFF. So a hero's pet is not an enemy.
			static uint8_t SourcePlayerIndex(bool playerControlled, uint8_t ownIndex, bool isPet, std::optional<uint8_t> ownerIndex);

			// Whether a hit from this source grows with the level: one whose source player index is
			// 0xFF, unless the hit says IgnoreDifficulty. INFERRED: the client has no damage code; this
			// is the native heal's rule (0x9e5d10, 0x9e5a20), and the thorns scripts set
			// IgnoreDifficulty on the damage they send back.
			static bool ScalesHit(uint8_t sourcePlayerIndex, Descriptors descriptors);
	};
}

#endif
