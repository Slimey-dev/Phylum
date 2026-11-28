// Include
#include "game/abilityunlocks.h"

#include <doctest/doctest.h>

#include <initializer_list>

using namespace Game;

// 0x9c2a60: an index below the count, or at exactly 5 the deployed hero's own squad ability.
TEST_CASE("IsUnlocked mirrors the client's unlocked test") {
	for (uint32_t index : { 0u, 1u, 2u }) {
		CHECK(AbilityUnlocks::IsUnlocked(3, index, 0));
	}
	for (uint32_t index : { 3u, 4u, 6u, 7u, 8u }) {
		CHECK_FALSE(AbilityUnlocks::IsUnlocked(3, index, 0));
	}

	CHECK(AbilityUnlocks::IsUnlocked(4, 3, 0));
	CHECK_FALSE(AbilityUnlocks::IsUnlocked(4, 6, 0));

	// At 5 only the squad slot of the deployed hero.
	CHECK(AbilityUnlocks::IsUnlocked(5, 4, 1));
	CHECK(AbilityUnlocks::IsUnlocked(5, 7, 1));
	CHECK_FALSE(AbilityUnlocks::IsUnlocked(5, 6, 1));
	CHECK_FALSE(AbilityUnlocks::IsUnlocked(5, 8, 1));
	CHECK(AbilityUnlocks::IsUnlocked(5, 6, 0));
	CHECK(AbilityUnlocks::IsUnlocked(5, 8, 2));
	CHECK_FALSE(AbilityUnlocks::IsUnlocked(5, 5, 0));

	for (uint32_t index = 0; index <= 8; ++index) {
		CHECK(AbilityUnlocks::IsUnlocked(AbilityUnlocks::All, index, 0));
	}
	CHECK_FALSE(AbilityUnlocks::IsUnlocked(AbilityUnlocks::All, 9, 0));
}

// 0xa05120: one more, and above 5 everything.
TEST_CASE("Next caps above five at nine") {
	CHECK(AbilityUnlocks::Next(1) == 2);
	CHECK(AbilityUnlocks::Next(3) == 4);
	CHECK(AbilityUnlocks::Next(4) == 5);
	CHECK(AbilityUnlocks::Next(5) == 9);
	CHECK(AbilityUnlocks::Next(9) == 9);
}

// 0xa054c0: the player's chain progression at or past the level's index.
TEST_CASE("HasBeaten is progress against the level") {
	CHECK_FALSE(AbilityUnlocks::HasBeaten(0, 1));
	CHECK(AbilityUnlocks::HasBeaten(1, 1));
	CHECK(AbilityUnlocks::HasBeaten(2, 1));
	CHECK(AbilityUnlocks::HasBeaten(24, 2));
	CHECK_FALSE(AbilityUnlocks::HasBeaten(0, 2));
	// The tutorial's index 0 counts as beaten by everyone.
	CHECK(AbilityUnlocks::HasBeaten(0, 0));
}

// INFERRED start table; off keeps everything unlocked.
TEST_CASE("Level start counts") {
	CHECK(AbilityUnlocks::StartCount(1, 0, true, true) == 3);
	CHECK(AbilityUnlocks::StartCount(1, 1, true, true) == 5);
	// Past 1-2 everything, in 1-1 too: a new account (chain_progression 24) has every ability.
	CHECK(AbilityUnlocks::StartCount(1, 2, true, true) == 9);
	CHECK(AbilityUnlocks::StartCount(1, 24, true, true) == 9);
	CHECK(AbilityUnlocks::StartCount(2, 0, true, true) == 5);
	CHECK(AbilityUnlocks::StartCount(2, 1, true, true) == 5);
	CHECK(AbilityUnlocks::StartCount(2, 2, true, true) == 9);
	CHECK(AbilityUnlocks::StartCount(5, 0, true, true) == 9);
	CHECK(AbilityUnlocks::StartCount(0, 0, true, true) == 9);
	CHECK(AbilityUnlocks::StartCount(1, 0, false, true) == 9);
	// Without the level's encounters no zone exists to unlock the rest.
	CHECK(AbilityUnlocks::StartCount(1, 0, true, false) == 9);
	CHECK(AbilityUnlocks::StartCount(2, 0, true, false) == 9);
	CHECK(AbilityUnlocks::StartCount(1, 0, false, false) == 9);

	// A beaten level starts with what its scripts would have given.
	CHECK(AbilityUnlocks::Next(AbilityUnlocks::Next(AbilityUnlocks::StartCount(1, 0, true, true))) == AbilityUnlocks::StartCount(1, 1, true, true));
	CHECK(AbilityUnlocks::Next(AbilityUnlocks::StartCount(2, 1, true, true)) == AbilityUnlocks::StartCount(2, 2, true, true));
}
