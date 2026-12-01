
#ifndef _GAME_CRYSTALDROPS_HEADER
#define _GAME_CRYSTALDROPS_HEADER

// Include
#include "lootroll.h"

#include <cstdint>
#include <string>
#include <vector>

namespace pugi {
	class xml_node;
}

// Game
namespace Game {
	// CrystalTuning
	// serverdata/crystaltuning/CrystalTuning.CrystalTuning.xml: the crystal level offsets and the crystal
	// nouns by level, as the client's crystal drop reads them (0xa17970, 0xa18390).
	class CrystalTuning {
		public:
			struct Level {
				int32_t offset = 0;
				float probability = 0;
			};
			struct Crystal {
				int32_t minLevel = 0;
				int32_t maxLevel = 0;
				int32_t weight = 0;
				std::string noun;
			};

			static CrystalTuning FromXml(const pugi::xml_node& root);

			// 0xa17970: L = sub + 10 tier (0x9bcc70), plus the offset of the first CrystalLevel entry whose
			// cumulative probability passes a Unit() draw (L when none does).
			int32_t RollLevel(uint32_t difficulty, LootRandom& random) const;
			// 0xa18390: among the crystals whose level range holds the level, one by weight (a Unit() draw
			// against the cumulative share). nullptr when none.
			const Crystal* RollCrystal(int32_t level, LootRandom& random) const;

			// The file's first field, which nTuning.CrystalBonus gives (0xa06fa0).
			float threeInARowBonusPercent = 0;
			std::vector<Level> levels;
			std::vector<Crystal> crystals;
	};

	// CrystalDropRule
	// 0xa184e0, one round of a death's crystal drop (0x9ce140 bit 4): nothing below difficulty 4
	// (property 0x35820747 of resource 0x3b01d7f6); chance % = value * 0.15 * (1 + the killer's
	// CrystalFind); a Below(100) draw under it drops a crystal. Rounds: one per player, a boss 1 or 2 per
	// player (Unit() > 0.5 gives 2); none for no type (the client's switch has every NpcType).
	namespace CrystalDropRule {
		constexpr uint32_t minDifficulty = 4;
		constexpr float valueScale = 0.15f;
		bool Passes(uint32_t difficulty, int32_t value, float crystalFind, LootRandom& random);
		uint32_t Rounds(uint32_t npcType, uint32_t players, LootRandom& random);
	}
}

#endif
