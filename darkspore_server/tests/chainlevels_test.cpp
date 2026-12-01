// Include
#include "game/chainlevels.h"

#include <string>

#include <doctest/doctest.h>

using namespace Game;

TEST_CASE("ChainLevels reads the game's table") {
	constexpr const char* text = R"(<?xml version="1.0"?>
<chainlevels>
	<ChainLevel>
		<entry>
			<unk1>zelems_1.Level</unk1>
			<unkInt>1</unkInt>
			<unk2>cam_fmv_02_zelems</unk2>
			<unk3>cam_fmv_02_zelems</unk3>
		</entry>
		<entry>
			<unk1>zelems_3.Level</unk1>
			<unkInt>1</unkInt>
			<unk5>vo_ship_flow_reinfect_zelems</unk5>
		</entry>
		<entry>
			<unk1>scaldron_4.Level</unk1>
			<unkInt>1</unkInt>
			<unk4>cam_fmv_08_epilogue</unk4>
		</entry>
	</ChainLevel>
	<unkFloat>150.00000</unkFloat>
</chainlevels>)";

	const auto table = ChainLevels::FromText(text);
	REQUIRE(table.Count() == 3);
	CHECK(table.LevelName(1) == "zelems_1");
	CHECK(table.Find(1)->unk2 == "cam_fmv_02_zelems");
	CHECK(table.Find(1)->unk3 == "cam_fmv_02_zelems");
	CHECK(table.Find(2)->unk5 == "vo_ship_flow_reinfect_zelems");
	CHECK(table.Find(2)->unk2.empty());
	CHECK(table.Find(3)->unk4 == "cam_fmv_08_epilogue");
	CHECK(table.Find(3)->index == 3);
	CHECK(table.GetVoteSeconds() == doctest::Approx(150.f));

	// Out of range gives nothing, never a read past the table.
	CHECK(table.Find(4) == nullptr);
	CHECK(table.Find(73) == nullptr);
	CHECK(table.Find(0xFFFFFFFF) == nullptr);
	CHECK(table.LevelName(4).empty());

	// Index 0 is the tutorial, which the table does not list.
	REQUIRE(table.Find(0) != nullptr);
	CHECK(table.LevelName(0) == "Darkspore_Tutorial_cryos_1");
}

TEST_CASE("ChainLevels keeps at most 72 entries and reads bad text as empty") {
	std::string text = "<chainlevels><ChainLevel>";
	for (int i = 0; i < 80; ++i) {
		text += "<entry><unk1>zelems_1.Level</unk1></entry>";
	}
	text += "</ChainLevel></chainlevels>";
	CHECK(ChainLevels::FromText(text).Count() == 72);
	CHECK(ChainLevels::FromText("not xml <").Count() == 0);
	CHECK(ChainLevels::FromText("not xml <").LevelName(0) == "Darkspore_Tutorial_cryos_1");
}

TEST_CASE("ChainLevels world, stage and tier follow the client's formula") {
	CHECK(ChainLevels::World(1) == 1);
	CHECK(ChainLevels::Stage(1) == 1);
	CHECK(ChainLevels::World(4) == 1);
	CHECK(ChainLevels::Stage(4) == 4);
	CHECK(ChainLevels::World(5) == 2);
	CHECK(ChainLevels::Stage(5) == 1);
	CHECK(ChainLevels::World(24) == 6);
	CHECK(ChainLevels::Stage(24) == 4);
	CHECK(ChainLevels::World(25) == 7);
	CHECK(ChainLevels::Stage(25) == 1);
	CHECK(ChainLevels::World(72) == 18);
	CHECK(ChainLevels::Stage(72) == 4);
	CHECK(ChainLevels::World(0) == 0);

	CHECK(ChainLevels::Tier(0) == 0);
	CHECK(ChainLevels::Tier(1) == 1);
	CHECK(ChainLevels::Tier(24) == 1);
	CHECK(ChainLevels::Tier(25) == 2);
	CHECK(ChainLevels::Tier(48) == 2);
	CHECK(ChainLevels::Tier(49) == 3);
	CHECK(ChainLevels::Tier(72) == 3);
}

TEST_CASE("ChainLevels fallback is the data's order of worlds 1 to 6") {
	const auto table = ChainLevels::Fallback();
	REQUIRE(table.Count() == 24);
	CHECK(table.LevelName(1) == "zelems_1");
	CHECK(table.LevelName(2) == "zelems_3");
	CHECK(table.LevelName(3) == "nocturna_4");
	// 6-1 and 6-2: the old table had them swapped.
	CHECK(table.LevelName(21) == "scaldron_2");
	CHECK(table.LevelName(22) == "scaldron_1");
	CHECK(table.LevelName(24) == "scaldron_4");
	CHECK(table.LevelName(0) == "Darkspore_Tutorial_cryos_1");
	CHECK(table.Find(25) == nullptr);
}

TEST_CASE("ChainLevels names an unknown index with an empty, non-null view") {
	const auto table = ChainLevels::FromText("<chainlevels><ChainLevel><entry><unk1>zelems_1.Level</unk1></entry></ChainLevel></chainlevels>");
	const auto name = table.LevelName(50);
	CHECK(name.empty());
	CHECK(name.data() != nullptr);
	CHECK(std::string(name.data()).empty());
}
