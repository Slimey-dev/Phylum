
// Include
#include "game/lootroll.h"

#include <doctest/doctest.h>

#include <deque>
#include <vector>

using namespace Game;

namespace {
	// Hands out the given draws in order; Unit() gives 0.5 and Below() 0 once they run out. Records
	// every n Below was asked for.
	class ScriptedLootRandom : public LootRandom {
		public:
			ScriptedLootRandom(std::deque<float> units, std::deque<uint32_t> belows) : mUnits(std::move(units)), mBelows(std::move(belows)) {}

			float Unit() override {
				++unitsDrawn;
				if (mUnits.empty()) {
					return 0.5f;
				}
				const float u = mUnits.front();
				mUnits.pop_front();
				return u;
			}

			uint32_t Below(uint32_t n) override {
				belowsAsked.push_back(n);
				if (mBelows.empty()) {
					return 0;
				}
				const uint32_t v = mBelows.front();
				mBelows.pop_front();
				return n ? v % n : 0;
			}

			int unitsDrawn = 0;
			std::vector<uint32_t> belowsAsked;

		private:
			std::deque<float> mUnits;
			std::deque<uint32_t> mBelows;
	};

	LootPreferences Prefs(std::vector<LootWeight> slots) {
		LootPreferences prefs;
		prefs.slots = std::move(slots);
		prefs.sciences = {
			{ 100, 0, LootScience::cyber }, { 100, 0, LootScience::chrono }, { 100, 0, LootScience::bio },
			{ 100, 0, LootScience::plasma }, { 100, 0, LootScience::necro },
		};
		prefs.uncommonChances = { 0, 20 };
		return prefs;
	}

	LootPreferences DefenseOnly() {
		return Prefs({ { 100, 1, LootSlot::defense } });
	}

	LootRigblockRecord Rig(uint32_t id, bool unique, uint32_t part = LootSlot::defense, uint32_t sci = 31, int32_t minLevel = 1) {
		LootRigblockRecord record;
		record.id = id;
		record.isUnique = unique;
		record.partMask = part;
		record.classMask = 7;
		record.sciMask = sci;
		record.minLevel = minLevel;
		record.maxLevel = 1000;
		return record;
	}

	LootSuffixRecord Suffix(uint32_t id, bool unique, bool basic, uint32_t part = 0x7f, uint32_t sci = 31) {
		LootSuffixRecord record;
		record.id = id;
		record.isUnique = unique;
		record.isBasic = basic;
		record.partMask = part;
		record.classMask = 7;
		record.sciMask = sci;
		record.minLevel = 1;
		record.maxLevel = 1000;
		return record;
	}

	LootPrefixRecord Prefix(uint32_t id, uint32_t part = 0x7f, uint32_t sci = 31) {
		LootPrefixRecord record;
		record.id = id;
		record.partMask = part;
		record.classMask = 7;
		record.sciMask = sci;
		record.minLevel = 1;
		record.maxLevel = 1000;
		return record;
	}

	LootRollParams InLevel(uint32_t difficulty, float pU, float pR, float pE) {
		LootRollParams params;
		params.difficulty = difficulty;
		params.uncommonChance = pU;
		params.rareChance = pR;
		params.epicChance = pE;
		return params;
	}
}

TEST_CASE("difficulty splits into tier and sub-level as 0x9bcc70") {
	CHECK(DifficultySplit::Of(1).tier == 1);
	CHECK(DifficultySplit::Of(1).sub == 1);
	CHECK(DifficultySplit::Of(4).tier == 1);
	CHECK(DifficultySplit::Of(4).sub == 4);
	CHECK(DifficultySplit::Of(5).tier == 2);
	CHECK(DifficultySplit::Of(5).sub == 1);
	CHECK(DifficultySplit::Of(72).tier == 18);
}

TEST_CASE("item levels at difficulty 1 by rarity") {
	const std::vector<int32_t> expected = { 6, 11, 16, 21, 11, 16, 21 };
	for (uint32_t r = 0; r < expected.size(); ++r) {
		CHECK(ItemLevel(1, r, false, 1) == expected[r]);
	}
	CHECK(ItemLevel(4, LootRarity::special, false, 1) == 20);
	CHECK(ItemLevel(2, LootRarity::special, false, 3) == 14);
	CHECK(ItemLevel(1, LootRarity::special, true, 1) == 17);
	CHECK(ItemLevel(4, LootRarity::special, false, 3) == 20); // no planets term on a tier's last level
}

// DifficultyTuning ItemLevelRange, d = 1..8: y = 11, 12, 13, 20, 21, 22, 23, 30, and x for d = 2..8 =
// 12, 13, 14, 21, 22, 23, 24 (serverdata/difficultytuning).
TEST_CASE("item levels agree with the data's ItemLevelRange") {
	const std::vector<int32_t> y = { 11, 12, 13, 20, 21, 22, 23, 30 };
	const std::vector<int32_t> x = { 12, 13, 14, 21, 22, 23, 24 };
	for (uint32_t d = 1; d <= 8; ++d) {
		CHECK(ItemLevel(d, LootRarity::special, false, 1) == y[d - 1]);
	}
	for (uint32_t d = 2; d <= 8; ++d) {
		CHECK(ItemLevel(d, LootRarity::uncommon, false, 1) == x[d - 2]);
	}
}

TEST_CASE("the roll's nested tails give the rarity") {
	CHECK(RarityForLootRoll(80, false, 20, 0, 0) == LootRarity::common);
	CHECK(RarityForLootRoll(81, false, 20, 0, 0) == LootRarity::uncommon);
	CHECK(RarityForLootRoll(100, false, 20, 0, 0) == LootRarity::uncommon);
	CHECK(RarityForLootRoll(97, false, 28, 7, 1.2f) == LootRarity::rare);
	CHECK(RarityForLootRoll(99, false, 28, 7, 1.2f) == LootRarity::epic);
	CHECK(RarityForLootRoll(83, true, 0, 17, 0) == LootRarity::special);
	CHECK(RarityForLootRoll(84, true, 0, 17, 0) == LootRarity::rarified);
	CHECK(RarityForLootRoll(100, true, 0, 17, 0) == LootRarity::rarified);
	CHECK(RarityForLootRoll(100, true, 0, 17, 1) == LootRarity::purified);
	CHECK(RarityForLootRoll(1, true, 0, 0, 0) == LootRarity::special);
}

TEST_CASE("a common item takes only basic suffixes") {
	LootCatalog catalog;
	catalog.Add(Rig(1, false));
	catalog.Add(Suffix(5, false, true));
	catalog.Add(Suffix(50, false, false));
	catalog.Add(Suffix(60, true, false));
	// slot, roll 0.1 -> 10: Common at pU 20
	ScriptedLootRandom random({ 0.5f, 0.1f }, { 0, 0 });
	const auto item = RollLoot(InLevel(1, 20, 0, 0), DefenseOnly(), catalog, random);
	REQUIRE(item);
	CHECK(item->rarity == LootRarity::common);
	CHECK(item->roll == 10);
	CHECK(item->itemLevel == 6);
	CHECK(item->suffix == 5);
	CHECK(random.belowsAsked == std::vector<uint32_t> { 1, 1 });

	// roll 0.9 -> 90: Uncommon takes both non-unique suffixes, basic or not.
	ScriptedLootRandom uncommon({ 0.5f, 0.9f }, { 0, 1 });
	const auto second = RollLoot(InLevel(1, 20, 0, 0), DefenseOnly(), catalog, uncommon);
	REQUIRE(second);
	CHECK(second->rarity == LootRarity::uncommon);
	CHECK(second->itemLevel == 11);
	CHECK(second->suffix == 50);
	CHECK(uncommon.belowsAsked == std::vector<uint32_t> { 1, 2 });
}

TEST_CASE("a unique item takes only unique rigblocks and suffixes") {
	LootCatalog catalog;
	catalog.Add(Rig(1, false));
	catalog.Add(Rig(2, true));
	catalog.Add(Suffix(5, false, true));
	catalog.Add(Suffix(60, true, false));
	LootRollParams params;
	params.unique = true;
	params.rareChance = 17;
	ScriptedLootRandom random({ 0.5f, 0.5f }, {});
	const auto item = RollLoot(params, DefenseOnly(), catalog, random);
	REQUIRE(item);
	CHECK(item->rigblock == 2);
	CHECK(item->suffix == 60);
	CHECK(item->rarity == LootRarity::special);
	CHECK(item->prefix == 0);
}

TEST_CASE("an epic item takes two different prefixes") {
	LootCatalog catalog;
	catalog.Add(Rig(1, false));
	catalog.Add(Suffix(50, false, false));
	catalog.Add(Prefix(100));
	catalog.Add(Prefix(101));
	catalog.Add(Prefix(102));
	// roll 1.0 -> 100: Epic at (20, 10, 5); prefix 1 at index 1, then 1 again (redrawn), then 2.
	ScriptedLootRandom random({ 0.5f, 0.999f }, { 0, 0, 1, 1, 2 });
	const auto item = RollLoot(InLevel(1, 20, 10, 5), DefenseOnly(), catalog, random);
	REQUIRE(item);
	CHECK(item->rarity == LootRarity::epic);
	CHECK(item->prefix == 101);
	CHECK(item->prefixSecondary == 102);
}

TEST_CASE("one prefix candidate gives the same prefix twice") {
	LootCatalog catalog;
	catalog.Add(Rig(1, false));
	catalog.Add(Suffix(50, false, false));
	catalog.Add(Prefix(100));
	ScriptedLootRandom random({ 0.5f, 0.999f }, {});
	const auto item = RollLoot(InLevel(1, 20, 10, 5), DefenseOnly(), catalog, random);
	REQUIRE(item);
	CHECK(item->prefix == 100);
	CHECK(item->prefixSecondary == 100);
}

TEST_CASE("a rare item with no prefix candidate gives nothing") {
	LootCatalog catalog;
	catalog.Add(Rig(1, false));
	catalog.Add(Suffix(50, false, false));
	catalog.Add(Prefix(100, LootSlot::weapon)); // the wrong slot
	ScriptedLootRandom random({ 0.5f, 0.95f }, {});
	const auto item = RollLoot(InLevel(1, 20, 10, 0), DefenseOnly(), catalog, random);
	CHECK_FALSE(item);
}

TEST_CASE("science is every bit at difficulty 1 and for weapons, else drawn") {
	LootCatalog catalog;
	catalog.Add(Rig(1, false, LootSlot::defense | LootSlot::weapon, LootScience::necro));
	catalog.Add(Suffix(50, false, true));

	// Difficulty 1: no science draw, the necro-only rigblock is eligible.
	ScriptedLootRandom first({ 0.5f, 0.1f }, {});
	CHECK(RollLoot(InLevel(1, 20, 0, 0), DefenseOnly(), catalog, first));
	CHECK(first.unitsDrawn == 2);

	// Difficulty 2, defense: the science is drawn; 0.1 is cyber (the first fifth), so nothing is eligible.
	ScriptedLootRandom second({ 0.5f, 0.1f, 0.1f }, {});
	CHECK_FALSE(RollLoot(InLevel(2, 20, 0, 0), DefenseOnly(), catalog, second));
	CHECK(second.unitsDrawn == 3);
	ScriptedLootRandom third({ 0.5f, 0.95f, 0.1f }, {});
	const auto necro = RollLoot(InLevel(2, 20, 0, 0), DefenseOnly(), catalog, third);
	REQUIRE(necro);
	CHECK(necro->science == LootScience::necro);

	// A weapon at difficulty 2 gets every science bit without a draw.
	ScriptedLootRandom weapon({ 0.5f, 0.1f }, {});
	const auto item = RollLoot(InLevel(2, 20, 0, 0), Prefs({ { 100, 1, LootSlot::weapon } }), catalog, weapon);
	REQUIRE(item);
	CHECK(item->science == LootScience::all);
	CHECK(weapon.unitsDrawn == 2);
}

TEST_CASE("no hands drop below difficulty 17") {
	LootCatalog catalog;
	catalog.Add(Rig(1, false, LootSlot::hand));
	catalog.Add(Suffix(50, false, true));
	const auto hands = Prefs({ { 100, 17, LootSlot::hand } });
	ScriptedLootRandom random({}, {});
	CHECK_FALSE(RollLoot(InLevel(16, 20, 0, 0), hands, catalog, random));
	CHECK(RollLoot(InLevel(17, 20, 0, 0), hands, catalog, random));
}

TEST_CASE("the cash-out roll retries past an empty draw") {
	LootCatalog catalog;
	catalog.Add(Rig(2, true, LootSlot::defense, LootScience::necro, 1));
	catalog.Add(Suffix(60, true, false));
	// Try 1: slot, science 0.1 (cyber, nothing eligible), roll. Try 2: slot, science 0.95 (necro), roll.
	ScriptedLootRandom random({ 0.5f, 0.1f, 0.5f, 0.5f, 0.95f, 0.5f }, {});
	const auto result = RollCashOutItem(2, 17, 0, 1, DefenseOnly(), catalog, random);
	CHECK(result.source == CashOutSource::Rolled);
	CHECK(result.item.rigblock == 2);
	CHECK(result.item.suffix == 60);
	CHECK(result.item.rarity == LootRarity::special);
	CHECK(result.item.itemLevel == 12);
}

TEST_CASE("a catalog no drawn science fits falls back to every science") {
	LootCatalog catalog;
	catalog.Add(Rig(2, true, LootSlot::defense, 32)); // a science bit no draw gives
	catalog.Add(Suffix(60, true, false, 0x7f, 0x3f)); // the suffix filter takes the rigblock's science
	ScriptedLootRandom random({}, {});
	const auto result = RollCashOutItem(2, 17, 0, 1, DefenseOnly(), catalog, random);
	CHECK(result.source == CashOutSource::AllScience);
	CHECK(result.item.rigblock == 2);
}

TEST_CASE("rolls that always need a missing prefix fall back to the first eligible Special item") {
	LootCatalog catalog;
	catalog.Add(Rig(2, true));
	catalog.Add(Rig(3, true));
	catalog.Add(Suffix(60, true, false));
	ScriptedLootRandom random({}, {});
	// pR 100: every roll is Rarified, which needs a prefix, and there is none.
	const auto result = RollCashOutItem(1, 100, 0, 1, DefenseOnly(), catalog, random);
	CHECK(result.source == CashOutSource::FirstEligible);
	CHECK(result.item.rigblock == 2);
	CHECK(result.item.suffix == 60);
	CHECK(result.item.rarity == LootRarity::special);
	CHECK(result.item.itemLevel == 11);
}

TEST_CASE("with no unique suffix the cash-out still gives a placeholder item") {
	LootCatalog catalog;
	catalog.Add(Rig(2, true));
	catalog.Add(Suffix(5, false, true));
	ScriptedLootRandom random({}, { 7 });
	const auto result = RollCashOutItem(1, 17, 0, 1, DefenseOnly(), catalog, random);
	CHECK(result.source == CashOutSource::Placeholder);
	CHECK(result.item.rigblock != 0);
	CHECK(result.item.rigblock >= 2);
	CHECK(result.item.rigblock <= 1573);
	CHECK(result.item.rarity == LootRarity::special);
	CHECK(result.item.suffix == 0);
}

TEST_CASE("the seeded generator's draws stay in range") {
	MtLootRandom random(1);
	for (int i = 0; i < 10000; ++i) {
		const float u = random.Unit();
		CHECK((u >= 0.f && u < 1.f));
		CHECK(random.Below(3) < 3);
	}
	CHECK(random.Below(0) == 0);
	CHECK(random.Below(1) == 0);
}
