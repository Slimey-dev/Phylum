
#ifndef _GAME_DIFFICULTYTUNING_HEADER
#define _GAME_DIFFICULTYTUNING_HEADER

// Include
#include <cstdint>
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

			// Per star level. 1 when the file has none.
			float GetStarModeHealthMult() const { return mTables.starModeHealthMult; }
			float GetStarModeDamageMult() const { return mTables.starModeDamageMult; }

		private:
			Tables mTables;
	};
}

#endif
