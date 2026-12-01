
// Include
#include "game/lootdrops.h"

#include <doctest/doctest.h>

#include <deque>
#include <string>

using namespace Game;

namespace {
	class Units : public LootRandom {
		public:
			explicit Units(std::deque<float> units) : mUnits(std::move(units)) {}
			float Unit() override {
				if (mUnits.empty()) {
					return 0.5f;
				}
				const float u = mUnits.front();
				mUnits.pop_front();
				return u;
			}
			uint32_t Below(uint32_t) override { return 0; }

		private:
			std::deque<float> mUnits;
	};

	constexpr uint32_t dnaBit = 1u << 4;
	constexpr uint32_t lootBit = 1u << 3;
}

TEST_CASE("no DNA drops below difficulty 1") {
	Units random({ 0.f, 0.5f });
	CHECK_FALSE(DnaDropRule::Roll(0, 4, 0.f, random));
}

TEST_CASE("DNA drops on a 25% draw") {
	Units miss({ 0.26f, 0.5f });
	CHECK_FALSE(DnaDropRule::Roll(1, 4, 0.f, miss));
	Units hit({ 0.24f, 0.5f });
	CHECK(DnaDropRule::Roll(1, 4, 0.f, hit));
}

// 1-1 (L = 11): 4 * value * 0.1 * 1.03^11 * r; a minion of value 4 gives 2.215 * r, one of value 6 3.32 * r.
TEST_CASE("the DNA amount of 1-1's minions") {
	CHECK(DnaDropRule::Amount(1, 4, 0.f, 0.5f) == 1);
	CHECK(DnaDropRule::Amount(1, 4, 0.f, 1.0f) == 2);
	CHECK(DnaDropRule::Amount(1, 4, 0.f, 1.5f) == 3);
	CHECK(DnaDropRule::Amount(1, 6, 0.f, 0.5f) == 2);
	CHECK(DnaDropRule::Amount(1, 6, 0.f, 1.0f) == 3);
	CHECK(DnaDropRule::Amount(1, 6, 0.f, 1.5f) == 5);
	// The r draw comes after the chance draw: Unit() 0 is r = 0.5.
	Units random({ 0.1f, 0.f });
	CHECK(*DnaDropRule::Roll(1, 6, 0.f, random) == 2);
	// Never less than 1.
	CHECK(DnaDropRule::Amount(1, 0, 0.f, 1.f) == 1);
}

TEST_CASE("the DNA growth curve is continuous where its base changes") {
	CHECK(DnaDropRule::Growth(71) == doctest::Approx(DnaDropRule::Growth(70) * 1.02));
	CHECK(DnaDropRule::Growth(131) == doctest::Approx(DnaDropRule::Growth(130) * 1.01));
	CHECK(DnaDropRule::Growth(11) == doctest::Approx(1.38423).epsilon(1e-5));
}

TEST_CASE("DNADropped scales the amount") {
	// value 10 at 1-1: 5.54 * r; with DNADropped 0.5, x1.5.
	CHECK(DnaDropRule::Amount(1, 10, 0.f, 1.f) == 6);
	CHECK(DnaDropRule::Amount(1, 10, 0.5f, 1.f) == 8);
}

TEST_CASE("heroes, pets and the players' team drop no DNA") {
	DnaVictim enemy;
	CHECK(DnaDropEligible(enemy));
	DnaVictim hero;
	hero.hero = true;
	CHECK_FALSE(DnaDropEligible(hero));
	DnaVictim pet;
	pet.pet = true;
	CHECK_FALSE(DnaDropEligible(pet));
	DnaVictim ally;
	ally.playersTeam = true;
	CHECK_FALSE(DnaDropEligible(ally));
}

TEST_CASE("an enemy marked by MarkCantDropLoot drops no DNA") {
	DnaVictim marked;
	marked.cantDropLoot = true;
	CHECK_FALSE(DnaDropEligible(marked));
	marked.cantDropLoot = false;
	CHECK(DnaDropEligible(marked));
}

TEST_CASE("an enemy drops DNA when its class lists DNA or nothing at all") {
	DnaVictim listed;
	listed.dropTypes = dnaBit;
	CHECK(DnaDropEligible(listed));
	DnaVictim lootOnly;
	lootOnly.dropTypes = lootBit;
	CHECK_FALSE(DnaDropEligible(lootOnly));
	DnaVictim noList;
	noList.dropTypes = 0xFFFFFFFFu;
	CHECK(DnaDropEligible(noList));
}

// 0x9ce140's loot branch with the constants of resource 0x3b01d7f6 (loot scale 0.45, Elite +30).
TEST_CASE("the death drop's loot chance") {
	CHECK(DeathDropRule::LootChance(1, 4, 0.f) == doctest::Approx(0.018));
	CHECK(DeathDropRule::LootChance(1, 4 + eliteDropBonus, 0.f) == doctest::Approx(0.153));
	CHECK(DeathDropRule::LootChance(1, 4, 0.5f) == doctest::Approx(0.027));
	CHECK(DeathDropRule::LootChance(1, 75, 0.f) == doctest::Approx(0.3375)); // the 1-1 captain
	CHECK(DeathDropRule::LootChance(2, 75, 0.f) == doctest::Approx(0.675));
}

namespace {
	class Belows : public LootRandom {
		public:
			explicit Belows(uint32_t below, float unit = 0.5f) : mBelow(below), mUnit(unit) {}
			float Unit() override { ++units; return mUnit; }
			uint32_t Below(uint32_t n) override { asked = n; return mBelow % n; }
			uint32_t asked = 0;
			int units = 0;
		private:
			uint32_t mBelow;
			float mUnit;
	};
}

TEST_CASE("the death drop's draws by NpcType") {
	Belows random(2);
	CHECK(DeathDropRule::DrawCount(0, 1, random) == 1); // Minion
	CHECK(DeathDropRule::DrawCount(1, 1, random) == 1); // Special
	CHECK(DeathDropRule::DrawCount(5, 1, random) == 1); // Agent
	CHECK(DeathDropRule::DrawCount(2, 1, random) == 2 + 3); // Boss: Below(3) + 3
	CHECK(random.asked == 3);
	CHECK(DeathDropRule::DrawCount(2, 2, random) == 2 + 6); // Below(5) + 6
	CHECK(random.asked == 5);
	CHECK(DeathDropRule::DrawCount(4, 2, random) == 2); // Interactable
	CHECK(DeathDropRule::DrawCount(7, 3, random) == 3); // Captain
	CHECK(DeathDropRule::DrawCount(3, 1, random) == 0); // Destructible
	CHECK(DeathDropRule::DrawCount(6, 1, random) == 0); // Victim
}

TEST_CASE("a draw passes below the chance") {
	Belows low(0, 0.3f);
	CHECK(DeathDropRule::LootDrops(7, 1, 75, 0.f, low) == 1); // 0.3 < 0.3375
	Belows high(0, 0.34f);
	CHECK(DeathDropRule::LootDrops(7, 1, 75, 0.f, high) == 0);
	Belows minion(0, 0.017f);
	CHECK(DeathDropRule::LootDrops(0, 1, 4, 0.f, minion) == 1);
	CHECK(minion.units == 1);
}

TEST_CASE("the container noun follows the rarity") {
	CHECK(std::string(LootNounForRarity(0)) == "loot_container_white.Noun");
	CHECK(std::string(LootNounForRarity(1)) == "loot_container_green.Noun");
	CHECK(std::string(LootNounForRarity(2)) == "Loot_Drop.Noun");
	CHECK(std::string(LootNounForRarity(3)) == "loot_container_purple.Noun");
	CHECK(LootNounForRarity(4) == nullptr);
}

TEST_CASE("no in-level item below difficulty 1") {
	LootPreferences prefs;
	LootCatalog catalog;
	Belows random(0);
	CHECK_FALSE(RollInLevelItem(0, prefs, catalog, random));
}
