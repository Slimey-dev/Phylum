
// Include
#include "game/lootcatalog.h"
#include "game/lootpreferences.h"

#include <doctest/doctest.h>
#include <pugixml.hpp>

#include <set>
#include <string>

using namespace Game;

namespace {
	// The fields the roll reads, in the shape of the game's lootpreferences XML (the same element names
	// and list format), with made-up values: the game's own file is not copied into the repo.
	const char* gameXml = R"(<lootpreferences>
	<slotChance_Offense>40.00000</slotChance_Offense>
	<slotChance_Defense>40.00000</slotChance_Defense>
	<slotChance_Utility>40.00000</slotChance_Utility>
	<slotChance_Weapon>40.00000</slotChance_Weapon>
	<slotChance_Foot>40.00000</slotChance_Foot>
	<slotChance_Hand>40.00000</slotChance_Hand>
	<scienceChance_Tech>50.00000</scienceChance_Tech>
	<scienceChance_Quantum>50.00000</scienceChance_Quantum>
	<scienceChance_Bio>50.00000</scienceChance_Bio>
	<scienceChance_Plasma>50.00000</scienceChance_Plasma>
	<scienceChance_Necro>50.00000</scienceChance_Necro>
	<npcDropRarityChances_Basic>100,85,80,77,74,70.5,67</npcDropRarityChances_Basic>
	<npcDropRarityChances_Uncommon>0,15,17,19,21,23,25</npcDropRarityChances_Uncommon>
	<npcDropRarityChances_Rare>0,0,3,4,5,6,7</npcDropRarityChances_Rare>
	<npcDropRarityChances_Epic>0,0,0,0,0.5,0.75,1</npcDropRarityChances_Epic>
	<majorLevelMultiplier>7</majorLevelMultiplier>
	<minorLevelMultiplier>2</minorLevelMultiplier>
	<lastMinorLevelBonus>3</lastMinorLevelBonus>
	<rarityLevelMultiplier>4</rarityLevelMultiplier>
	<itemCost_Multiplier>10.00000</itemCost_Multiplier>
	<itemCost_LevelPower>1.05000</itemCost_LevelPower>
	<itemCost_RoundingVal>5</itemCost_RoundingVal>
	<minDropLevel_Hands>13</minDropLevel_Hands>
	<minDropLevel_Feet>7</minDropLevel_Feet>
	<minDropLevel_Weapons>1</minDropLevel_Weapons>
	<minDropLevel_Offense>1</minDropLevel_Offense>
	<minDropLevel_Defense>1</minDropLevel_Defense>
	<minDropLevel_Utility>1</minDropLevel_Utility>
</lootpreferences>)";

	// The same slots and minimum levels in another order.
	const char* reorderedXml = R"(<lootpreferences>
	<minDropLevel_Utility>1</minDropLevel_Utility>
	<slotChance_Hand>40.00000</slotChance_Hand>
	<minDropLevel_Hands>13</minDropLevel_Hands>
	<slotChance_Weapon>40.00000</slotChance_Weapon>
	<minDropLevel_Feet>7</minDropLevel_Feet>
	<slotChance_Foot>40.00000</slotChance_Foot>
	<minDropLevel_Defense>1</minDropLevel_Defense>
	<slotChance_Utility>40.00000</slotChance_Utility>
	<minDropLevel_Weapons>1</minDropLevel_Weapons>
	<slotChance_Defense>40.00000</slotChance_Defense>
	<minDropLevel_Offense>1</minDropLevel_Offense>
	<slotChance_Offense>40.00000</slotChance_Offense>
	<npcDropRarityChances_Uncommon>0,15</npcDropRarityChances_Uncommon>
</lootpreferences>)";

	LootPreferences Load(const char* xml) {
		pugi::xml_document document;
		REQUIRE(document.load_string(xml));
		return LootPreferences::FromXml(document.child("lootpreferences"));
	}

	std::set<uint32_t> Bits(const LootTable& table) {
		std::set<uint32_t> bits;
		for (const auto& entry : table.entries) {
			bits.insert(entry.bit);
		}
		return bits;
	}
}

TEST_CASE("rarity chances are the comma lists' entries at the tier") {
	const auto prefs = Load(gameXml);
	const auto tier1 = prefs.Rarity(1);
	CHECK(tier1.uncommon == doctest::Approx(15));
	CHECK(tier1.rare == doctest::Approx(0));
	CHECK(tier1.epic == doctest::Approx(0));
	const auto tier5 = prefs.Rarity(5);
	CHECK(tier5.uncommon == doctest::Approx(23));
	CHECK(tier5.rare == doctest::Approx(6));
	CHECK(tier5.epic == doctest::Approx(0.75));
	CHECK(prefs.Rarity(99).uncommon == doctest::Approx(25));
	CHECK(prefs.uncommonChances.size() == 7);
}

TEST_CASE("the slot table at difficulty 1 holds defense, offense, utility and weapon at 25% each") {
	const auto table = Load(gameXml).SlotTable(1);
	CHECK(Bits(table) == std::set<uint32_t> { LootSlot::defense, LootSlot::offense, LootSlot::utility, LootSlot::weapon });
	for (const auto bit : { LootSlot::defense, LootSlot::offense, LootSlot::utility, LootSlot::weapon }) {
		CHECK(table.Share(bit) == doctest::Approx(0.25));
	}
	CHECK(table.entries.back().cumulative == 1.f);
}

TEST_CASE("feet and hands join the slot table at their minimum drop levels") {
	const auto prefs = Load(gameXml);
	CHECK(Bits(prefs.SlotTable(6)).count(LootSlot::foot) == 0);
	CHECK(Bits(prefs.SlotTable(7)).count(LootSlot::foot) == 1);
	CHECK(Bits(prefs.SlotTable(7)).count(LootSlot::hand) == 0);
	CHECK(Bits(prefs.SlotTable(12)).count(LootSlot::hand) == 0);
	CHECK(Bits(prefs.SlotTable(13)).count(LootSlot::hand) == 1);
	CHECK(prefs.SlotTable(13).Share(LootSlot::hand) == doctest::Approx(1.0 / 6));
}

TEST_CASE("the slot table does not depend on the XML's order") {
	const auto a = Load(gameXml).SlotTable(13);
	const auto b = Load(reorderedXml).SlotTable(13);
	REQUIRE(a.entries.size() == b.entries.size());
	for (size_t i = 0; i < a.entries.size(); ++i) {
		CHECK(a.entries[i].bit == b.entries[i].bit);
		CHECK(a.entries[i].cumulative == doctest::Approx(b.entries[i].cumulative));
	}
	// Every draw maps to the same bit.
	for (float u = 0.f; u < 1.f; u += 0.01f) {
		CHECK(a.Draw(u) == b.Draw(u));
	}
}

TEST_CASE("the science table holds all five sciences evenly") {
	const auto table = Load(gameXml).ScienceTable(2);
	CHECK(Bits(table).size() == 5);
	CHECK(table.Share(LootScience::necro) == doctest::Approx(0.2));
}

TEST_CASE("item levels are read and the item cost follows itemCost") {
	const auto prefs = Load(gameXml);
	CHECK(prefs.majorLevelMultiplier == 7);
	CHECK(prefs.minorLevelMultiplier == 2);
	CHECK(prefs.lastMinorLevelBonus == 3);
	CHECK(prefs.rarityLevelMultiplier == 4);
	// 10 * 1.05^11 = 17.10 -> 15; 10 * 1.05^16 = 21.83 -> 20; 10 * 1.05^100 = 1315.01 -> 1315
	CHECK(prefs.ItemCost(11) == 15);
	CHECK(prefs.ItemCost(16) == 20);
	CHECK(prefs.ItemCost(100) == 1315);
}
