#include <doctest/doctest.h>

#include "game/difficultytuning.h"
#include "game/npcscaling.h"

using Game::Descriptors;
using Game::DifficultyTuning;
using Game::NpcScaling;

namespace {
	// The first five rows of the game's DifficultyTuning file, and its star values.
	DifficultyTuning GameRows() {
		DifficultyTuning::Tables tables;
		tables.healthIncreases = { 0.6f, 0.72f, 0.86f, 1.03f, 1.28f };
		tables.damageIncreases = { 1.f, 1.05f, 1.1f, 1.16f, 1.39f };
		tables.starModeHealthMult = 1.2f;
		tables.starModeDamageMult = 1.05f;
		return DifficultyTuning(std::move(tables));
	}

	Descriptors Flags(std::initializer_list<Descriptors> list) {
		uint32_t value = 0;
		for (const auto flag : list) {
			value |= static_cast<uint32_t>(flag);
		}
		return static_cast<Descriptors>(value);
	}
}

TEST_CASE("a 1-1 Hybrid and Reparatron get 60 percent of their class health") {
	const auto tuning = GameRows();
	// Hybrid 22 and Reparatron 18 in their class files, playerCountHealthScale 1, solo.
	CHECK(NpcScaling::MaxHealth(tuning, 22.f, 1, 0, 1, 1.f) == doctest::Approx(13.2f));
	CHECK(NpcScaling::MaxHealth(tuning, 18.f, 1, 0, 1, 1.f) == doctest::Approx(10.8f));
}

TEST_CASE("enemy health follows the level, the star level and the player count") {
	const auto tuning = GameRows();
	// 2-1
	CHECK(NpcScaling::MaxHealth(tuning, 22.f, 5, 0, 1, 1.f) == doctest::Approx(28.16f));
	// Beyond the table: its last row.
	CHECK(NpcScaling::MaxHealth(tuning, 22.f, 200, 0, 1, 1.f) == doctest::Approx(28.16f));
	// The tutorial's level index 0: unscaled.
	CHECK(NpcScaling::MaxHealth(tuning, 22.f, 0, 0, 1, 1.f) == doctest::Approx(22.f));
	// One star: x 1.2
	CHECK(NpcScaling::MaxHealth(tuning, 22.f, 1, 1, 1, 1.f) == doctest::Approx(15.84f));
	// Two players: x (1 + 1 x scale)
	CHECK(NpcScaling::MaxHealth(tuning, 22.f, 1, 0, 2, 1.f) == doctest::Approx(26.4f));
	CHECK(NpcScaling::MaxHealth(tuning, 22.f, 1, 0, 2, 0.25f) == doctest::Approx(16.5f));
	CHECK(NpcScaling::HealthMultiplier(tuning, 1, 0) == doctest::Approx(0.6f));
}

TEST_CASE("enemy damage follows DamagePercentIncrease") {
	const auto tuning = GameRows();
	CHECK(NpcScaling::DamageMultiplier(tuning, 1, 0) == doctest::Approx(1.f));
	CHECK(NpcScaling::DamageMultiplier(tuning, 5, 0) == doctest::Approx(1.39f));
	CHECK(NpcScaling::DamageMultiplier(tuning, 0, 0) == doctest::Approx(1.f));
	CHECK(NpcScaling::DamageMultiplier(tuning, 1, 1) == doctest::Approx(1.05f));

	const auto basic = Flags({ Descriptors::IsMelee, Descriptors::IsBasic });
	CHECK(NpcScaling::ScalesHit(0xFF, basic));
	CHECK_FALSE(NpcScaling::ScalesHit(0, basic));
	CHECK_FALSE(NpcScaling::ScalesHit(2, basic));
	CHECK_FALSE(NpcScaling::ScalesHit(0xFF, Flags({ Descriptors::IsBasic, Descriptors::IgnoreDifficulty })));
}

TEST_CASE("a hero's pet counts for its owner, not as an enemy") {
	// A hero: its own index.
	CHECK(NpcScaling::SourcePlayerIndex(true, 1, false, std::nullopt) == 1);
	// A pet class with a hero owner: the owner's index.
	CHECK(NpcScaling::SourcePlayerIndex(false, 0xFF, true, uint8_t { 0 }) == 0);
	// A pet with no owner, and an owned creature that is not a pet class: enemies.
	CHECK(NpcScaling::SourcePlayerIndex(false, 0xFF, true, std::nullopt) == 0xFF);
	CHECK(NpcScaling::SourcePlayerIndex(false, 0xFF, false, uint8_t { 0 }) == 0xFF);
	// An enemy's pet class owned by an enemy stays an enemy.
	CHECK(NpcScaling::SourcePlayerIndex(false, 0xFF, true, uint8_t { 0xFF }) == 0xFF);
}

TEST_CASE("an NPC's heal grows with the player count") {
	CHECK(NpcScaling::HealPlayerFactor(1) == doctest::Approx(1.f));
	CHECK(NpcScaling::HealPlayerFactor(3) == doctest::Approx(1.8f));
	CHECK(NpcScaling::HealPlayerFactor(0) == doctest::Approx(1.f));
	CHECK(NpcScaling::HealPlayerFactor(5) == doctest::Approx(1.f));
}
