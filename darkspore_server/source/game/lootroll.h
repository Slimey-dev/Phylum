
#ifndef _GAME_LOOTROLL_HEADER
#define _GAME_LOOTROLL_HEADER

// Include
#include "lootcatalog.h"
#include "lootpreferences.h"

#include <cstdint>
#include <optional>
#include <random>
#include <string_view>

// Game
namespace Game {
	// Client rarities (0x43a170 names them; the cash-out colours at 0x9c95c0): in-level Common 0,
	// Uncommon 1, Rare 2, Epic 3; unique (cash-out) Special 4, Rarified 5, Purified 6. The web API and
	// the account store these plus one (the client's part parser 0x4acc60 subtracts 1).
	namespace LootRarity {
		constexpr uint32_t common = 0;
		constexpr uint32_t uncommon = 1;
		constexpr uint32_t rare = 2;
		constexpr uint32_t epic = 3;
		constexpr uint32_t special = 4;
		constexpr uint32_t rarified = 5;
		constexpr uint32_t purified = 6;
	}

	// 0x9bcc70 with LevelsPerTier 4: difficulty d is sub-level `sub` (1..4) of tier `tier`
	// (1-1..1-4 are tier 1, 2-1 starts tier 2).
	struct DifficultySplit {
		uint32_t tier = 0;
		uint32_t sub = 0;
		static constexpr uint32_t levelsPerTier = 4;
		static DifficultySplit Of(uint32_t difficulty);
	};

	// 0x9cadd0: an item's level from the difficulty, its client rarity, the bonus flag and the planets
	// completed: rarity term (r<4 ? r-1 : r-4) * rarityLevelMultiplier, + majorLevelMultiplier * tier,
	// + minorLevelMultiplier * sub, + lastMinorLevelBonus when the bonus flag is set and again for a
	// unique item on a tier's last level, + min(planets-1, 3) when planets > 1 and not on a tier's last
	// level.
	int32_t ItemLevel(const LootPreferences& prefs, uint32_t difficulty, uint32_t rarity, bool bonus, uint32_t planets);
	int32_t ItemLevel(uint32_t difficulty, uint32_t rarity, bool bonus, uint32_t planets);

	// What one roll gives (the client's mLootItem): record ids (0 = none), the level, the client
	// rarity, the roll number 1..100, and the slot and science the roll drew.
	struct LootItem {
		uint32_t rigblock = 0;
		uint32_t suffix = 0;
		uint32_t prefix = 0;
		uint32_t prefixSecondary = 0;
		int32_t itemLevel = 0;
		uint32_t rarity = 0;
		uint32_t roll = 0;
		uint32_t slot = 0;
		uint32_t science = 0;

		bool operator==(const LootItem&) const = default;
	};

	// The client's two draws: Unit() in [0, 1) (0xae54a0) and Below(n) in 0..n-1 (0xc9cd40).
	class LootRandom {
		public:
			virtual ~LootRandom() = default;
			virtual float Unit() = 0;
			virtual uint32_t Below(uint32_t n) = 0;
	};

	class MtLootRandom : public LootRandom {
		public:
			explicit MtLootRandom(uint32_t seed) : mGenerator(seed) {}
			float Unit() override;
			uint32_t Below(uint32_t n) override;

		private:
			std::mt19937 mGenerator;
	};

	struct LootRollParams {
		uint32_t difficulty = 1;
		bool unique = false;
		float uncommonChance = 0; // pU, %
		float rareChance = 0; // pR, %
		float epicChance = 0; // pE, %
		bool bonus = false;
		uint32_t planets = 1;
		// Instead of the drawn science (the cash-out's second fallback); the science draw is still made.
		std::optional<uint32_t> forcedScience;
	};

	// 0x9cd990, the client's only loot roll. Draws in the client's order: the slot (Unit), the science
	// (Unit; all bits at difficulty 1 or for a weapon, without a draw), the roll (Unit, ceil * 100), the
	// rarity by nested tails, the item level, then uniformly (Below) a rigblock, a suffix and the
	// prefixes. nullopt when no rigblock, no suffix or no needed prefix is eligible (the client then
	// leaves the item empty).
	std::optional<LootItem> RollLoot(const LootRollParams& params, const LootPreferences& prefs, const LootCatalog& catalog, LootRandom& random);

	// The client rarity a roll number gives (the nested tails of 0x9cd990).
	uint32_t RarityForLootRoll(uint32_t roll, bool unique, float uncommonChance, float rareChance, float epicChance);

	// Filters 0x9cce60, 0x9ccf80, 0x9cd0d0, for checks.
	bool RigblockEligible(const LootRigblockRecord& record, bool unique, uint32_t slot, uint32_t science, int32_t level);
	bool SuffixEligible(const LootSuffixRecord& record, uint32_t rarity, uint32_t slot, uint32_t rigScience, int32_t level);
	bool PrefixEligible(const LootPrefixRecord& record, uint32_t slot, uint32_t rigScience, int32_t level);
	bool RarityNeedsPrefix(uint32_t rarity);
	bool RarityNeedsSecondPrefix(uint32_t rarity);

	enum class CashOutSource { Rolled, AllScience, FirstEligible, Placeholder };
	std::string_view CashOutSourceName(CashOutSource source);

	struct CashOutItem {
		LootItem item;
		CashOutSource source = CashOutSource::Rolled;
	};

	// One cash-out item: RollLoot with unique = 1, pR = the block's 0x64, pE = its 0x74, no bonus.
	// INFERRED, all of it: the client has no cash-out roll, so the arguments are the ones the client's
	// bands and the block's fields suggest (docs/loot.md). It always gives an item, since slot 0 empty
	// means "no player" (0x407ec9): up to 16 rolls, then one with every science bit, then the first
	// unique rigblock eligible at the Special level with its first eligible unique suffix, then the old
	// placeholder (a random LootRigblock 2..1573, Special, no affix). Every fallback is INFERRED.
	CashOutItem RollCashOutItem(uint32_t difficulty, uint32_t rarifiedChance, uint32_t purifiedChance, uint32_t planets,
		const LootPreferences& prefs, const LootCatalog& catalog, LootRandom& random);
	constexpr int cashOutRetries = 16;
}

#endif
