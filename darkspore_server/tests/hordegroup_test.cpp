#include <doctest/doctest.h>

#include "game/director.h"
#include "utils/functions.h"

#include <algorithm>
#include <vector>

using Game::DirectorClassEntry;
using Game::DirectorEnemy;
using Game::DirectorPool;
using Game::ScriptedDirectorRandom;

namespace {
	constexpr uint32_t minionA = 101, minionB = 102, minionC = 103, minionD = 104, minionE = 105;
	constexpr uint32_t specialA = 201, specialB = 202, specialC = 203;
	constexpr int32_t plenty = 100000;

	DirectorEnemy Enemy(uint32_t noun, int32_t challenge = 1, bool hordeLegal = true) {
		return { noun, challenge, hordeLegal };
	}

	DirectorClassEntry Entry(uint32_t noun, uint32_t minDifficulty, uint32_t maxDifficulty, bool hordeLegal = true) {
		return { noun, minDifficulty, maxDifficulty, hordeLegal, 1 };
	}

	// Each section has one minion and one special of its own; the level has them all.
	DirectorPool Pool() {
		DirectorPool pool;
		pool.sections[0] = { { Enemy(minionA) }, { Enemy(specialA) } };
		pool.sections[1] = { { Enemy(minionB) }, { Enemy(specialB) } };
		pool.sections[2] = { { Enemy(minionC) }, { Enemy(specialC) } };
		pool.sections[3] = { { Enemy(minionA), Enemy(minionB), Enemy(minionC) }, { Enemy(specialA), Enemy(specialB), Enemy(specialC) } };
		return pool;
	}

	size_t Count(const std::vector<uint32_t>& group, uint32_t noun) {
		return std::ranges::count(group, noun);
	}

	size_t Specials(const std::vector<uint32_t>& group) {
		return Count(group, specialA) + Count(group, specialB) + Count(group, specialC);
	}

	// A random whose first rolls are the neighbour (below 0.5 is the section below) and the
	// specials cap, then zeros.
	ScriptedDirectorRandom Rolls(float neighbour, float cap, uint32_t specialSection = 0) {
		return ScriptedDirectorRandom({ neighbour, cap }, { specialSection });
	}
}

TEST_CASE("a horde group rolls the neighbour, the specials section, the cap, then one unused roll a pass (0x9fdd50)") {
	auto pool = Pool();
	for (auto& minion : pool.sections[3].minions) {
		minion.challenge = 5;
	}
	// (1 + 0.2 * 1) * (5 + 5) = 12 spends the budget after two members
	ScriptedDirectorRandom random({ 0.7f, 0.9f, 0.5f, 0.5f, 0.123f }, { 1, 0, 2 });
	const auto group = Game::BuildHordeGroup(pool, 3, 12, 1, random);
	CHECK(group == std::vector<uint32_t> { minionA, minionC });
	CHECK(random.UnitsLeft() == 1);
	CHECK(random.PicksLeft() == 0);
	CHECK(random.Overruns() == 0);
}

TEST_CASE("a horde group takes its specials first, up to the cap") {
	auto random = Rolls(0.7f, 0.24f);
	const auto group = Game::BuildHordeGroup(Pool(), 3, plenty, 1, random);
	REQUIRE(group.size() == Game::directorMaxGroupSize);
	CHECK(group[0] == specialA);
	CHECK(group[1] == specialA);
	CHECK(Specials(group) == 2);
}

TEST_CASE("the horde specials cap: 20% by difficulty, 5% two, 35% one, otherwise none") {
	const auto specialsFor = [](float roll, uint32_t difficulty) {
		auto random = Rolls(0.7f, roll);
		return Specials(Game::BuildHordeGroup(Pool(), 3, plenty, difficulty, random));
	};

	// Under 0.2: 2 below difficulty 9, 3 below 21, 4 below 33, no cap after
	CHECK(specialsFor(0.19f, 8) == 2);
	CHECK(specialsFor(0.19f, 9) == 3);
	CHECK(specialsFor(0.19f, 20) == 3);
	CHECK(specialsFor(0.19f, 21) == 4);
	CHECK(specialsFor(0.19f, 33) == Game::directorMaxGroupSize);
	// 0.2 to 0.25: two; to 0.6: one; then none
	CHECK(specialsFor(0.24f, 40) == 2);
	CHECK(specialsFor(0.59f, 40) == 1);
	CHECK(specialsFor(0.6f, 40) == 0);
}

TEST_CASE("after three specials a horde takes the level's specials") {
	auto random = Rolls(0.7f, 0.19f, 1);
	const auto group = Game::BuildHordeGroup(Pool(), 3, plenty, 21, random);
	CHECK(Count(group, specialB) == 3);
	// The fourth: the level's first, with every pick 0
	CHECK(Count(group, specialA) == 1);
}

TEST_CASE("horde minions come from the section for 7, then the neighbour and the section until 13, then the level") {
	auto pool = Pool();
	pool.sections[3].minions = { Enemy(minionE) };
	// Section A's neighbour below is C (-1 wraps to 2)
	auto random = Rolls(0.4f, 0.9f);
	const auto group = Game::BuildHordeGroup(pool, 0, plenty, 1, random);
	REQUIRE(group.size() == Game::directorMaxGroupSize);
	CHECK(std::vector<uint32_t>(group.begin(), group.begin() + 7) == std::vector<uint32_t>(7, minionA));
	CHECK(std::vector<uint32_t>(group.begin() + 7, group.begin() + 13) == std::vector<uint32_t>(6, minionC));
	CHECK(std::vector<uint32_t>(group.begin() + 13, group.end()) == std::vector<uint32_t>(2, minionE));

	// Section C's neighbour above is A (3 wraps to 0): 7 of C, 6 of A (first of A, C), then the
	// level's first two, A again
	auto above = Rolls(0.5f, 0.9f);
	const auto fromC = Game::BuildHordeGroup(Pool(), 2, plenty, 1, above);
	CHECK(std::vector<uint32_t>(fromC.begin(), fromC.begin() + 7) == std::vector<uint32_t>(7, minionC));
	CHECK(Count(fromC, minionA) == 6 + 2);
}

TEST_CASE("the level's neighbour above is past the sections: the asset lists, kept to the preloaded nouns") {
	auto pool = Pool();
	pool.sections[3].minions = { Enemy(minionA), Enemy(minionB, 1, false) };
	const std::vector<DirectorClassEntry> assets {
		Entry(minionD, 1, 24), // not one of the six the client preloads
		Entry(minionA, 1, 24, false), // not horde legal
		Entry(minionB, 25, 48), // another difficulty
		Entry(minionB, 1, 24)
	};

	auto random = Rolls(0.5f, 0.9f);
	const auto group = Game::BuildHordeGroup(pool, 3, plenty, 1, random, assets);
	REQUIRE(group.size() == Game::directorMaxGroupSize);
	CHECK(Count(group, minionD) == 0);
	CHECK(std::vector<uint32_t>(group.begin() + 7, group.begin() + 13) == std::vector<uint32_t>(6, minionB));
	CHECK(Count(group, minionA) == 9);
}

TEST_CASE("a horde group without section minions falls back on the level's, then on all of them") {
	auto pool = Pool();
	pool.sections[0].minions.clear();
	auto random = Rolls(0.4f, 0.9f);
	const auto fromLevel = Game::BuildHordeGroup(pool, 0, plenty, 1, random);
	CHECK(fromLevel.size() == Game::directorMaxGroupSize);
	CHECK(Count(fromLevel, minionA) + Count(fromLevel, minionB) + Count(fromLevel, minionC) == Game::directorMaxGroupSize);

	// No horde-legal minion anywhere: the level's, horde legal or not (0x9fdcc0)
	DirectorPool illegal;
	illegal.sections[3].minions = { Enemy(minionD, 1, false) };
	auto again = Rolls(0.4f, 0.9f);
	const auto anyway = Game::BuildHordeGroup(illegal, 0, plenty, 1, again);
	CHECK(anyway == std::vector<uint32_t>(Game::directorMaxGroupSize, minionD));

	DirectorPool empty;
	auto none = Rolls(0.4f, 0.9f);
	CHECK(Game::BuildHordeGroup(empty, 3, plenty, 1, none).empty());
}

TEST_CASE("a horde group stops at 15 members or once its budget is spent") {
	auto random = Rolls(0.7f, 0.9f);
	CHECK(Game::BuildHordeGroup(Pool(), 3, plenty, 1, random).size() == Game::directorMaxGroupSize);

	// 1, then (1.2 * 2) = 2.4, then (1.4 * 3) = 4.2 is too dear for 4, and so is every type after
	auto tight = Rolls(0.7f, 0.9f);
	CHECK(Game::BuildHordeGroup(Pool(), 3, 4, 1, tight).size() == 2);

	auto none = Rolls(0.7f, 0.9f);
	CHECK(Game::BuildHordeGroup(Pool(), 3, 0, 1, none).empty());
}

TEST_CASE("the boss is one of the level's and the planet's bosses in range, as 0x9fd260") {
	const uint32_t zelemBoss = utils::hash_id("ZelemBoss.Noun");
	const std::vector<DirectorClassEntry> none;
	const std::vector<DirectorClassEntry> planet { Entry(zelemBoss, 1, 24), Entry(minionA, 25, 48) };

	ScriptedDirectorRandom random;
	CHECK(Game::PickBoss(none, planet, 8, random) == zelemBoss);
	CHECK(Game::PickBoss(none, planet, 30, random) == minionA);
	CHECK(Game::PickBoss(none, none, 8, random) == 0);

	// Two in range: shuffled, the first taken (each element swaps with one at or before it)
	const std::vector<DirectorClassEntry> level { Entry(specialA, 1, 24) };
	ScriptedDirectorRandom first({}, { 1 });
	CHECK(Game::PickBoss(level, planet, 8, first) == specialA);
	ScriptedDirectorRandom swapped({}, { 0 });
	CHECK(Game::PickBoss(level, planet, 8, swapped) == zelemBoss);
}

TEST_CASE("1-1 ends with its captain and 2-4 with the planet boss (INFERRED rule)") {
	const uint32_t captain = utils::hash_id("ZelemSpecialHaster_Captain.Noun");
	const uint32_t zelemBoss = utils::hash_id("ZelemBoss.Noun");
	const std::vector<DirectorClassEntry> captains {
		Entry(captain, 1, 24), Entry(utils::hash_id("ZelemSpecialOne_Captain_2.Noun"), 25, 48)
	};

	ScriptedDirectorRandom random;
	const uint32_t levelCaptain = Game::PickCaptain(captains, 1, random);
	CHECK(levelCaptain == captain);
	CHECK(Game::FinalEncounterNoun(1, zelemBoss, levelCaptain) == captain);
	CHECK(Game::FinalEncounterNoun(8, zelemBoss, levelCaptain) == zelemBoss);
	CHECK(Game::IsBossDifficulty(4));
	CHECK(Game::IsBossDifficulty(8));
	CHECK_FALSE(Game::IsBossDifficulty(1));
	CHECK_FALSE(Game::IsBossDifficulty(5));
	CHECK_FALSE(Game::IsBossDifficulty(0));

	// One missing: the other leads
	CHECK(Game::FinalEncounterNoun(8, 0, captain) == captain);
	CHECK(Game::FinalEncounterNoun(1, zelemBoss, 0) == zelemBoss);
	CHECK(Game::FinalEncounterNoun(1, 0, 0) == 0);
}
