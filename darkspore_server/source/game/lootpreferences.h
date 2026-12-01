
#ifndef _GAME_LOOTPREFERENCES_HEADER
#define _GAME_LOOTPREFERENCES_HEADER

// Include
#include <array>
#include <cstdint>
#include <vector>

namespace pugi {
	class xml_node;
}

// Game
namespace Game {
	// One weighted choice of the client's slot or science table (20-byte entries at LootPreferences
	// +0x378 / +0x37c): the weight, the lowest difficulty it may drop at, and its bit.
	struct LootWeight {
		float weight = 0;
		uint32_t minDropLevel = 0;
		uint32_t bit = 0;
	};

	// A table ready to draw from, as 0x9cd1f0 builds it for one difficulty: entries below their
	// minDropLevel removed, the rest normalised, sorted (0x9cc5f0) and made cumulative. Draw(u) is the
	// bit of the first entry whose cumulative weight is >= u, as 0x9cd990 walks it.
	struct LootTable {
		struct Entry {
			float cumulative = 0;
			float share = 0;
			uint32_t bit = 0;
		};
		std::vector<Entry> entries;

		uint32_t Draw(float unit) const;
		// The share of one bit (0 when it is not in the table).
		float Share(uint32_t bit) const;
	};

	// The three nested rarity chances (in %) the in-level roll takes at one tier (0x9cdf40):
	// pU = npcDropRarityChances_Uncommon[tier], pR = _Rare[tier], pE = _Epic[tier].
	struct RarityChances {
		float uncommon = 0;
		float rare = 0;
		float epic = 0;
	};

	// LootPreferences
	// serverdata/lootpreferences/lootpreferences1.LootPreferences.xml: every value the loot roll reads.
	class LootPreferences {
		public:
			static LootPreferences FromXml(const pugi::xml_node& root);

			LootTable SlotTable(uint32_t difficulty) const;
			LootTable ScienceTable(uint32_t difficulty) const;
			// The comma lists have 19 values (index 0..18); a tier outside gives the nearest end.
			RarityChances Rarity(uint32_t tier) const;

			// The item level terms (0x9cadd0 reads them at +0x22c, +0x230, +0x234; 0x9c9a90 the rarity one).
			int32_t majorLevelMultiplier = 10;
			int32_t minorLevelMultiplier = 1;
			int32_t lastMinorLevelBonus = 6;
			int32_t rarityLevelMultiplier = 5;

			// itemCost_*: a part's price round(Multiplier * LevelPower^level / RoundingVal) * RoundingVal.
			float itemCostMultiplier = 20;
			float itemCostLevelPower = 1.03f;
			int32_t itemCostRoundingVal = 10;
			uint32_t ItemCost(uint32_t level) const;

			std::vector<LootWeight> slots;
			std::vector<LootWeight> sciences;
			std::vector<float> basicChances;
			std::vector<float> uncommonChances;
			std::vector<float> rareChances;
			std::vector<float> epicChances;

			bool Loaded() const { return !slots.empty() && !uncommonChances.empty(); }
	};
}

#endif
