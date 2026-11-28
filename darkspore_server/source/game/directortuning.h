#ifndef _GAME_DIRECTORTUNING_HEADER
#define _GAME_DIRECTORTUNING_HEADER

// Include
#include <cstdint>
#include <vector>

namespace pugi {
	class xml_node;
}

// Game
namespace Game {
	// DirectorTuning
	// The game's DirectorTuning asset: two tables indexed by difficulty - 1. The client registers
	// its fields at 0xf72660-0xf727fa as OrbDifficultyScale (+0, floats) and HordeDifficultyWave
	// (+8, ints), and raw/DirectorTuning.9342c4d3.bin holds the same numbers. The exported XML
	// names them HealthPercentIncrease and DamagePercentIncrease, which is wrong; the order is right.
	// The client never reads HordeDifficultyWave: only the server did.
	class DirectorTuning {
		public:
			DirectorTuning() = default;
			DirectorTuning(std::vector<float> orbDifficultyScale, std::vector<int32_t> hordeDifficultyWave);

			// Reads the <directortuning> root of the exported file.
			static DirectorTuning FromXml(const pugi::xml_node& root);

			// data/serverdata/directortuning, read on first use.
			static const DirectorTuning& Game();

			// How many waves a horde has (4 at difficulty 1 to 4, 5 from 5, 6 from 37, 7 from 61).
			// Outside the table it gives the nearest end, and 0 when the table is empty.
			int32_t GetHordeWaves(uint32_t difficulty) const;

			// The orb drop's scale (0x9ce140 multiplies challengeValue by it). Same rules.
			float GetOrbDifficultyScale(uint32_t difficulty) const;

			// The scale as the death drop takes it (0x9ce140): 1.0 past the table's end (OrbScaleAt).
			float GetOrbScale(uint32_t difficulty) const;

		private:
			std::vector<float> mOrbDifficultyScale;
			std::vector<int32_t> mHordeDifficultyWave;
	};
}

#endif
