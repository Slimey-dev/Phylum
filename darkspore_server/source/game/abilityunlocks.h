#ifndef _GAME_ABILITYUNLOCKS_HEADER
#define _GAME_ABILITYUNLOCKS_HEADER

// Include
#include <cstdint>

// Game
namespace Game::AbilityUnlocks {
	// The client's own "everything unlocked" count: the player's constructor sets it (0x9c3917),
	// and UnlockNextAbility makes anything above 5 this (0xa05120).
	constexpr int32_t All = 9;

	// Whether ability index i may be used with this many unlocked, as the client's 0x9c2a60: i below
	// the count, or, at a count of exactly 5, the deployed hero's own squad ability (6 + its deck
	// index). Signed, as the client compares.
	bool IsUnlocked(int32_t count, uint32_t index, uint32_t currentDeckIndex);

	// nPlayer.UnlockNextAbility (0xa05120): one more, and anything above 5 becomes All.
	int32_t Next(int32_t count);

	// nPlayer.HasBeatenThisLevel (0xa054c0): the player's chain progression (LabsPlayer field 17,
	// client player + 0x125c) at or past the chain level's index (game + 8), compared signed.
	bool HasBeaten(uint32_t chainProgression, uint32_t levelIndex);

	// What a player's progress through the tutorial chain has unlocked: 3 after Cryos, 5 once 1-1 is
	// beaten (its zone and boss unlocks), All once 1-2 is (its squad unlock).
	int32_t Earned(uint32_t chainProgression);

	// The count a level starts with. INFERRED: the client has no rule of its own (it only keeps
	// what the server sends in LabsPlayer field 21), and the native server's values are not known.
	// In 1-1 (index 1) and 1-2 (index 2, zelems_3) it is what the player earned, at least 5 in 1-2:
	// so each tutorial unlock opens the button its client script blinks, and a player past a level
	// starts with what its scripts give. Every other level, the Cryos tutorial (index 0) included,
	// starts at All: past 1-2 the MapRoom needs progress 2 (Earned is All there), and a Continue from
	// 1-1 and 1-2 comes through their unlocks (SAVE_PROGRESSION raises the progress at the Cash Out).
	int32_t AtLevelStart(uint32_t levelIndex, uint32_t chainProgression);

	// The count a player starts a level with: AtLevelStart, or All when unlocks are off
	// (ABILITY_UNLOCKS) or the level's encounters are (DIRECTOR_ENCOUNTERS): without them there is no
	// trigger zone, so nothing could unlock the rest.
	int32_t StartCount(uint32_t levelIndex, uint32_t chainProgression, bool unlocksOn, bool encountersOn);
}

#endif
