#include <doctest/doctest.h>

#include "game/effectlist.h"

using Game::EffectList;

TEST_CASE("each copy of one effect gets its own index, removed newest first") {
	EffectList effects;
	const auto first = effects.Add(7);
	const auto second = effects.Add(7);
	const auto third = effects.Add(7);
	CHECK(first != second);
	CHECK(second != third);
	CHECK(effects.Remove(7) == third);
	CHECK(effects.Remove(7) == second);
	CHECK(effects.Remove(7) == first);
	CHECK(effects.Remove(7) == 0);
}

TEST_CASE("removing an effect never touches another effect's index") {
	EffectList effects;
	const auto rocks = effects.Add(1);
	const auto shield = effects.Add(2);
	CHECK(effects.Remove(2) == shield);
	CHECK(effects.Remove(1) == rocks);
}

TEST_CASE("a freed index is reused, and removing by index drops that copy") {
	EffectList effects;
	const auto first = effects.Add(7);
	effects.Add(7);
	CHECK(effects.RemoveByIndex(first));
	CHECK_FALSE(effects.RemoveByIndex(first));
	CHECK(effects.Add(9) == first);
	CHECK(effects.Remove(7) != 0);
	CHECK(effects.Remove(7) == 0);
}

TEST_CASE("no index past the client's 16 slots is ever handed out") {
	EffectList effects;
	for (int i = 0; i < 40; ++i) {
		const auto index = effects.Add(100 + i);
		CHECK(index >= 1);
		CHECK(index <= EffectList::maxIndexes);
	}
}

TEST_CASE("with every slot held, the oldest copy makes room and its index is reused") {
	EffectList effects;
	const auto oldest = effects.Add(1);
	for (int i = 0; i < EffectList::maxIndexes - 1; ++i) {
		uint8_t evicted = 99;
		effects.Add(100 + i, &evicted);
		CHECK(evicted == 0);
	}

	uint8_t evicted = 0;
	uint32_t evictedEffect = 0;
	const auto index = effects.Add(3, &evicted, &evictedEffect);
	CHECK(evicted == oldest);
	CHECK(evictedEffect == 1);
	CHECK(index == oldest);
	CHECK(effects.Remove(1) == 0);
	CHECK(effects.Remove(3) == index);

	// A freed slot is taken before anything is dropped.
	effects.Add(4, &evicted, &evictedEffect);
	CHECK(evicted == 0);
	CHECK(evictedEffect == 0);
}

TEST_CASE("with every slot held, a pile of copies of one effect goes before a lone held effect") {
	EffectList effects;
	const auto aura = effects.Add(1);
	const auto firstLeak = effects.Add(2);
	for (int i = 0; i < EffectList::maxIndexes - 2; ++i) {
		effects.Add(2);
	}

	uint8_t evicted = 0;
	uint32_t evictedEffect = 0;
	CHECK(effects.Add(3, &evicted, &evictedEffect) == firstLeak);
	CHECK(evicted == firstLeak);
	CHECK(evictedEffect == 2);
	// The aura is still held at its own index.
	CHECK(effects.Remove(1) == aura);
}

TEST_CASE("a teleporter that leaks one powerdown per lock keeps its state effect") {
	// nModifier_Security_Teleporter_Template: lock removes the state effect, adds powerdown, then
	// adds inactive over the powerdown's handle; unlock removes that, adds powerup, removes it, adds active.
	constexpr uint32_t active = 1, powerdown = 2, inactive = 3, powerup = 4;
	EffectList effects;
	uint8_t state = effects.Add(active);
	for (int cycle = 0; cycle < 30; ++cycle) {
		CHECK(effects.RemoveByIndex(state));
		effects.Add(powerdown);
		state = effects.Add(inactive);
		CHECK(state != 0);
		CHECK(state <= EffectList::maxIndexes);

		CHECK(effects.RemoveByIndex(state));
		const auto up = effects.Add(powerup);
		CHECK(effects.RemoveByIndex(up));
		state = effects.Add(active);
		CHECK(state != 0);
		CHECK(state <= EffectList::maxIndexes);
	}
}
