
// Include
#include "game/lootrules.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <string>

using namespace Game;

namespace {
	// A stand-in with LootRules.lua's interface: [1] gives back its arguments so their order shows, [2]
	// reads nObjectiveStatus at call time, as the game's does.
	const char* standIn = R"lua(
		nLootRules = {}
		nLootRules[1] = function(planets, tier, gold, silver, bronze, none, bonus, lootFind)
			local b = 0
			if bonus then b = 1 end
			return planets * 1000 + tier, gold * 100 + silver * 10 + bronze, none * 10 + b + lootFind * 100
		end
		nLootRules[2] = function(gold, silver, bronze, none)
			return nObjectiveStatus.Gold
		end
	)lua";

	LootMedals Medals(uint32_t gold, uint32_t silver, uint32_t bronze, uint32_t none = 0) {
		LootMedals medals;
		medals.gold = gold;
		medals.silver = silver;
		medals.bronze = bronze;
		medals.none = none;
		return medals;
	}
}

TEST_CASE("the loot rules wrapper passes the arguments in the game's order") {
	const auto script = LootRulesScript::FromChunk(standIn, "standin");
	REQUIRE(script);
	const auto chances = (*script)->Chances(3, 7, Medals(4, 2, 1, 5), true, 0.0);
	REQUIRE(chances);
	CHECK(chances->slots == 3007);
	CHECK(chances->rareChance == 421);
	CHECK(chances->epicChance == 51);
	const auto found = (*script)->Chances(1, 1, Medals(0, 0, 0, 0), false, 0.25);
	REQUIRE(found);
	CHECK(found->epicChance == 25);
}

TEST_CASE("the wrapper defines nObjectiveStatus with GlobalDefinitions' values") {
	const auto script = LootRulesScript::FromChunk(standIn, "standin");
	REQUIRE(script);
	const auto medal = (*script)->OverallMedal(Medals(1, 0, 0));
	REQUIRE(medal);
	CHECK(*medal == 4);
}

TEST_CASE("planets 0 is refused without calling the rules") {
	const auto script = LootRulesScript::FromChunk(R"lua(
		nLootRules = {}
		nLootRules[1] = function() called = true; return 1, 2, 3 end
	)lua", "counting");
	REQUIRE(script);
	const auto chances = (*script)->Chances(0, 1, Medals(1, 0, 0), false, 0.0);
	CHECK_FALSE(chances);
	CHECK(chances.error().find("planets") != std::string::npos);
}

TEST_CASE("a failing rule gives its error message") {
	const auto script = LootRulesScript::FromChunk(R"lua(
		nLootRules = {}
		nLootRules[1] = function() error("no medals here") end
	)lua", "failing");
	REQUIRE(script);
	const auto chances = (*script)->Chances(1, 1, Medals(1, 0, 0), false, 0.0);
	REQUIRE_FALSE(chances);
	CHECK(chances.error().find("no medals here") != std::string::npos);
}

TEST_CASE("a chunk that does not load, or defines no rules, is an error with a message") {
	const auto broken = LootRulesScript::FromChunk("this is not lua", "broken");
	REQUIRE_FALSE(broken);
	CHECK(broken.error().find("broken") != std::string::npos);
	const auto none = LootRulesScript::FromChunk("x = 1", "empty");
	REQUIRE_FALSE(none);
	CHECK(none.error().find("nLootRules") != std::string::npos);
	CHECK_FALSE(LootRulesScript::FromFile("/nonexistent/LootRules.lua"));
}

// Worked by hand from LootRules.lua's arithmetic (notes: research-data/lootrules-examples.txt).
TEST_CASE("the C++ copy of nLootRules[1] gives the worked examples") {
	CHECK(LootRulesExpected(1, 1, Medals(3, 0, 0), false, 0) == LootChances { 1, 18, 0 });
	CHECK(LootRulesExpected(1, 1, Medals(2, 1, 2), false, 0) == LootChances { 1, 17, 0 });
	CHECK(LootRulesExpected(1, 5, Medals(1, 1, 1), false, 0) == LootChances { 1, 10, 1 });
	CHECK(LootRulesExpected(2, 3, Medals(2, 2, 2), false, 0) == LootChances { 2, 14, 0 });
	CHECK(LootRulesExpected(3, 10, Medals(4, 3, 2), true, 0.1) == LootChances { 3, 31, 5 });
	CHECK(LootRulesExpected(4, 18, Medals(12, 0, 0), true, 0) == LootChances { 4, 45, 14 });
	CHECK(LootRulesExpected(6, 18, Medals(18, 0, 0), false, 0) == LootChances { 4, 38, 11 });
	CHECK(LootRulesExpected(1, 1, Medals(0, 0, 0, 3), false, 0) == LootChances { 1, 0, 0 });
	// Two levels of 2/1/2: 34 / 2 + 4 = 21; one level's 2/1/2 at planets 2: 8.5 + 4 = 12.5 -> 13.
	CHECK(LootRulesExpected(2, 1, Medals(4, 2, 4), false, 0) == LootChances { 2, 21, 0 });
	CHECK(LootRulesExpected(2, 1, Medals(2, 1, 2), false, 0) == LootChances { 2, 13, 0 });
}

// The game's own bytecode, when DARKSPORE_DATA names the server's data folder.
TEST_CASE("the game's LootRules.lua gives the worked examples") {
	const char* dataFolder = std::getenv("DARKSPORE_DATA");
	if (!dataFolder) {
		MESSAGE("DARKSPORE_DATA is not set; skipped");
		return;
	}
	const auto path = std::filesystem::path(dataFolder) / "serverdata" / "lua" / "LootRules.lua";
	const auto script = LootRulesScript::FromFile(path);
	REQUIRE_MESSAGE(script, (script ? std::string() : script.error()));
	const auto check = [&script](uint32_t planets, uint32_t tier, const LootMedals& medals, bool bonus, double lootFind, LootChances expected) {
		const auto chances = (*script)->Chances(planets, tier, medals, bonus, lootFind);
		REQUIRE(chances);
		CHECK(*chances == expected);
		CHECK(*chances == LootRulesExpected(planets, tier, medals, bonus, lootFind));
	};
	check(1, 1, Medals(3, 0, 0), false, 0, { 1, 18, 0 });
	check(1, 5, Medals(1, 1, 1), false, 0, { 1, 10, 1 });
	check(2, 3, Medals(2, 2, 2), false, 0, { 2, 14, 0 });
	check(3, 10, Medals(4, 3, 2), true, 0.1, { 3, 31, 5 });
	check(4, 18, Medals(12, 0, 0), true, 0, { 4, 45, 14 });
	check(6, 18, Medals(18, 0, 0), false, 0, { 4, 38, 11 });
	check(1, 1, Medals(0, 0, 0, 3), false, 0, { 1, 0, 0 });
	check(2, 1, Medals(2, 1, 2), false, 0, { 2, 13, 0 });
	CHECK(*(*script)->OverallMedal(Medals(3, 0, 0)) == 4);
	CHECK(*(*script)->OverallMedal(Medals(2, 1, 0)) == 3);
	CHECK(*(*script)->OverallMedal(Medals(0, 0, 3)) == 2);
	CHECK(*(*script)->OverallMedal(Medals(0, 0, 0, 3)) == 1);
}
