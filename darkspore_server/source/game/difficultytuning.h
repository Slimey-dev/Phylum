
#ifndef _GAME_DIFFICULTYTUNING_HEADER
#define _GAME_DIFFICULTYTUNING_HEADER

// Include
#include <cstdint>
#include <utility>
#include <vector>

namespace pugi {
	class xml_node;
}

// Game
namespace Game {
	// DifficultyTuning
	// Values from the game's DifficultyTuning file that change with difficulty. The difficulty
	// is the level number, counted the way the chain counts levels: 1 is 1-1, 5 is 2-1.
	class DifficultyTuning {
		public:
			struct Tables {
				std::vector<float> ratingConversions;
				std::vector<float> healthIncreases;
				std::vector<float> damageIncreases;
				// ItemLevelRange (x, y) per difficulty: y is the Special item level, x for d >= 2 the
				// Uncommon one (0x9cadd0 gives the same, docs/loot.md).
				std::vector<std::pair<float, float>> itemLevelRanges;
				// ExpectedAvatarLevel per difficulty (72 entries: 4, 5, 5, 6, ...).
				std::vector<float> expectedAvatarLevels;
				float starModeHealthMult = 1.f;
				float starModeDamageMult = 1.f;
			};

			DifficultyTuning() = default;
			explicit DifficultyTuning(std::vector<float> ratingConversions);
			explicit DifficultyTuning(Tables tables);

			// Reads the <difficultytuning> root of the game's file.
			static DifficultyTuning FromXml(const pugi::xml_node& root);

			// data/serverdata/difficultytuning, read on first use.
			static const DifficultyTuning& Game();

			// Rating points that make one percent (nTuning.DefenseRatingPerPercent). Outside the
			// table it gives the nearest end, and 0 when the table is empty.
			float GetRatingConversion(uint32_t difficulty) const;

			// HealthPercentIncrease and DamagePercentIncrease: factors on an enemy's health and
			// output (client 0x9e2430 and 0x9e5a20). Outside the table they give the nearest end,
			// and 1 when the table is empty.
			float GetHealthIncrease(uint32_t difficulty) const;
			float GetDamageIncrease(uint32_t difficulty) const;

			// ItemLevelRange's (x, y) of a difficulty; (0, 0) outside the table.
			std::pair<float, float> GetItemLevelRange(uint32_t difficulty) const;
			size_t ItemLevelRangeCount() const { return mTables.itemLevelRanges.size(); }
			// ExpectedAvatarLevel of a difficulty; 0 outside the table.
			uint32_t GetExpectedAvatarLevel(uint32_t difficulty) const;

			// Per star level. 1 when the file has none.
			float GetStarModeHealthMult() const { return mTables.starModeHealthMult; }
			float GetStarModeDamageMult() const { return mTables.starModeDamageMult; }

		private:
			Tables mTables;
	};
}

#endif
