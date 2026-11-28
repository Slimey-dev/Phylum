
#ifndef _GAME_XPTABLE_HEADER
#define _GAME_XPTABLE_HEADER

// Include
#include <array>
#include <cstddef>
#include <cstdint>

// Game
namespace Game {
	// XpTable
	// The client's level table: ServerData.package resource 0x3b01d7f6, property 0xc0b32f0f, 99 ints,
	// loaded into the vector at 0x1164ca0 (0x9cf190). Entry i is the top XP of level i+1. The client
	// derives levels and bar fractions from total XP with it: the HUD (0x9c3350), the telemetry
	// (0x43e9a0) and the cash-out panel (0x407540).
	namespace XpTable {
		constexpr size_t levels = 99;
		extern const std::array<uint32_t, levels> table;

		// The last entry. 0x9cea00 maps any higher XP to level 1, so no XP the server sends may pass it.
		constexpr uint32_t maxClientXp = 2410500;
		// The account levels the server keeps (the hub's max level). INFERRED: the client table stops
		// at 99, so a level-100 account shows level 99 at 100% wherever the client derives the level.
		constexpr uint32_t maxAccountLevel = 100;

		// 0x9cea00: 1 + the first i with table[i] >= xp, and 1 when xp is above the whole table.
		uint32_t LevelForXp(uint32_t xp);
		// 0x9cea40: 0 below level 2, else table[level-2] + 1.
		uint32_t MinXpForLevel(uint32_t level);
		// What the client shows as a level's fill, 0..100 (cash-out 0x408128-0x4081cc; the HUD at
		// 0x9c3350 is the same without the * 100, and full at level 99 and above).
		double PercentForXp(uint32_t xp);

		// xp clamped to what the client can show.
		uint32_t ClientXp(uint32_t xp);

		// Account values the client can show. The level is kept (it drives the unlocks) and clamped to
		// 1..100; the XP is moved into that level's range of the client table. Level 100 has no row, so
		// it gets the table's last value. INFERRED policy: the original account rules are unknown.
		uint32_t NormaliseLevel(uint32_t level);
		uint32_t NormaliseXp(uint32_t level, uint32_t xp);

		// cPlayer::mAvatarXP (+0x1250, reflector field 16) is the total XP as a float (0x9c3330 truncates
		// it; 0x9c3350 subtracts the level's minimum), not a fraction of the level.
		float AvatarXpField(uint32_t level, uint32_t xp);
	}
}

#endif
