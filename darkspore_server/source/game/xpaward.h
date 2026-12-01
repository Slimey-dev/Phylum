
#ifndef _GAME_XPAWARD_HEADER
#define _GAME_XPAWARD_HEADER

// Include
#include <cstdint>

// Game
namespace Game {
	class DifficultyTuning;

	// XpAward
	// INFERRED, all of it: neither the client nor the data holds an XP rule (nothing in the client adds to
	// cPlayer +0x1250). One completed level gives the XP span of level E in the client's level table,
	// where E is DifficultyTuning's ExpectedAvatarLevel for the level's difficulty: a mission moves a
	// player about one level at the level the designers expected for it. 1-1 (E = 4): 6000 - 3000 = 3000.
	namespace XpAward {
		// The span of level `expectedLevel` (clamped to 1..99) in the client table.
		uint32_t SpanOfLevel(uint32_t expectedLevel);
		// For one completed level of difficulty d.
		uint32_t ForLevel(uint32_t difficulty, const DifficultyTuning& tuning);

		struct Result {
			uint32_t level = 1;
			uint32_t xp = 0;
		};
		// An account's level and XP after `gain`: XP capped at the client table's top (2,410,500), the level
		// the client derives from it, never lowered, at most 100.
		Result Apply(uint32_t level, uint32_t xp, uint32_t gain);
	}
}

#endif
