// Include
#include "game/markersetroll.h"
#include "game/level.h"

#include "utils/functions.h"

#include <doctest/doctest.h>

#include <pugixml.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

using namespace Game;

// The expected draws are the generator worked by hand (state = state * 0x278dde6d mod 2^32, draw =
// int32(state) / 2^32 + 0.5), done in Python; the expected picks come from
// notes5/machines/tools/roll_all.py, which reads the client's own Level and Markerset assets from
// AssetData_Binary.package (not the server data), so they do not come from the code under test.

TEST_CASE("the client's variant generator: seed 0 is 0xaaaaaaaa, and 1-1's seed draws as worked by hand") {
	ClientVariantRandom zero(0);
	ClientVariantRandom same(0xaaaaaaaa);
	CHECK(zero.GetState() == 0xaaaaaaaa);
	for (int i = 0; i < 4; ++i) {
		CHECK(zero.Next() == same.Next());
	}

	// GamePrepareForStart's seed for 1-1: FNV-1 of "zelems_1_ai_1.Markerset".
	const uint32_t seed = utils::hash_id("zelems_1_ai_1.Markerset");
	CHECK(seed == 0xe0403b58);
	ClientVariantRandom random(seed);
	CHECK(random.Next() == 1179096184 / 4294967296.0 + 0.5);
	CHECK(random.GetState() == 0x46479478);
	CHECK(random.Next() == 223495960 / 4294967296.0 + 0.5);
	CHECK(random.Next() == -706276040 / 4294967296.0 + 0.5);
	CHECK(random.Next() == -1348298536 / 4294967296.0 + 0.5);
	CHECK(random.GetState() == 0xafa298d8);
}

TEST_CASE("a pick takes the first sorted weight whose running sum reaches the draw") {
	// Equal weights keep their order: thirds.
	CHECK(PickVariant({ 2.f, 2.f, 2.f }, 0.0) == 0u);
	CHECK(PickVariant({ 2.f, 2.f, 2.f }, 0.33) == 0u);
	// 1-1's "objects" draw, 0.3356: just past the first third, so the second (Smart_Objects_2).
	CHECK(PickVariant({ 2.f, 2.f, 2.f }, 0.33555729500949383) == 1u);
	CHECK(PickVariant({ 2.f, 2.f, 2.f }, 0.99) == 2u);

	// The heavy one goes last whatever the Level's order: 5, 2, 2 sorts to 2, 2, 5 (2/9, 2/9, 5/9).
	CHECK(PickVariant({ 5.f, 2.f, 2.f }, 0.1) == 1u);
	CHECK(PickVariant({ 5.f, 2.f, 2.f }, 0.3) == 2u);
	CHECK(PickVariant({ 5.f, 2.f, 2.f }, 0.5) == 0u);
	// In the Level's order 2, 2, 5 the same draws pick 0, 1 and 2.
	CHECK(PickVariant({ 2.f, 2.f, 5.f }, 0.1) == 0u);
	CHECK(PickVariant({ 2.f, 2.f, 5.f }, 0.3) == 1u);
	CHECK(PickVariant({ 2.f, 2.f, 5.f }, 0.5) == 2u);

	// Nothing: no weights, or weights that add up to 0.
	CHECK_FALSE(PickVariant({}, 0.5).has_value());
	CHECK_FALSE(PickVariant({ 0.f, 0.f }, 0.5).has_value());
}

TEST_CASE("groups roll in their hash order, one draw each, and \"none\" loads whole") {
	// 1-1's variant groups in the Level's order, with two "none" sets among them.
	const std::vector<VariantEntry> entries {
		{ "zelems_1_default.Markerset", "none", 1.f, {} },
		{ "zelems_1_Obelisk_1.Markerset", "obelisks", 2.f, {} },
		{ "zelems_1_Obelisk_2.Markerset", "obelisks", 2.f, {} },
		{ "zelems_1_Obelisk_3.Markerset", "obelisks", 2.f, {} },
		{ "zelems_1_Smart_Objects_1.Markerset", "objects", 2.f, {} },
		{ "zelems_1_Smart_Objects_2.Markerset", "objects", 2.f, {} },
		{ "zelems_1_Smart_Objects_3.Markerset", "objects", 2.f, {} },
		{ "zelems_1_AI_WandererA.Markerset", "none", 1.f, {} },
		{ "zelems_1_AI_SpikeB2.Markerset", "AI_SpikeB2", 2.f, {} },
		{ "zelems_1_AI_SpikeB2b.Markerset", "AI_SpikeB2", 2.f, {} },
		{ "zelems_1_AI_SpikeB2c.Markerset", "AI_SpikeB2", 2.f, {} },
		{ "zelems_1_Ai_Horde_1.Markerset", "Horde", 2.f, {} },
		{ "zelems_1_Ai_Horde_2.Markerset", "Horde", 2.f, {} },
		{ "zelems_1_Ai_Horde_4.Markerset", "Horde", 5.f, {} },
	};
	const auto roll = RollClientVariants(entries, 0xe0403b58);

	// Hash order: AI_SpikeB2 0x152ba3e8, obelisks 0x5dd7dc2b, objects 0x65122d2f, Horde 0xeec45c55 (not
	// the names' order, which would put Horde second and give "objects" the fourth draw).
	REQUIRE(roll.groups.size() == 4);
	CHECK(roll.groups[0].groupHash == 0x152ba3e8);
	CHECK(roll.groups[1].groupHash == 0x5dd7dc2b);
	CHECK(roll.groups[2].groupHash == 0x65122d2f);
	CHECK(roll.groups[3].groupHash == 0xeec45c55);
	CHECK(roll.groups[0].chosen == "zelems_1_AI_SpikeB2c.Markerset");
	CHECK(roll.groups[1].chosen == "zelems_1_Obelisk_2.Markerset");
	CHECK(roll.groups[2].chosen == "zelems_1_Smart_Objects_2.Markerset");
	CHECK(roll.groups[3].chosen == "zelems_1_Ai_Horde_1.Markerset");

	const std::vector<std::string> expected {
		"zelems_1_default.Markerset", "zelems_1_AI_WandererA.Markerset",
		"zelems_1_AI_SpikeB2c.Markerset", "zelems_1_Obelisk_2.Markerset", "zelems_1_Smart_Objects_2.Markerset", "zelems_1_Ai_Horde_1.Markerset"
	};
	CHECK(roll.markersets == expected);

	// The group's case does not matter: the client compares lowercase hashes.
	CHECK(IsUnrolledVariantGroup("none"));
	CHECK(IsUnrolledVariantGroup("None"));
	CHECK(IsUnrolledVariantGroup(""));
	CHECK_FALSE(IsUnrolledVariantGroup("objects"));
}

TEST_CASE("a group that picks nothing still takes its draw, and a markerset whose condition the mask lacks is skipped") {
	const std::vector<VariantEntry> entries {
		// Two groups; whichever hash is lower takes the first draw.
		{ "zero_1", "zero", 0.f, {} },
		{ "zero_2", "zero", 0.f, {} },
		{ "objects_1", "objects", 1.f, {} },
		{ "objects_2", "objects", 1.f, {} },
		{ "objects_3", "objects", 1.f, {} },
	};
	const uint32_t zeroHash = utils::hash_id("zero");
	const uint32_t objectsHash = utils::hash_id("objects");
	const auto roll = RollClientVariants(entries, 0xe0403b58);
	REQUIRE(roll.groups.size() == 2);
	const auto& zero = roll.groups[zeroHash < objectsHash ? 0 : 1];
	const auto& objects = roll.groups[zeroHash < objectsHash ? 1 : 0];
	CHECK(zero.chosen.empty());
	// The second draw went to the later group: the empty one used its draw.
	ClientVariantRandom random(0xe0403b58);
	const double first = random.Next();
	const double second = random.Next();
	CHECK(roll.groups[0].draw == first);
	CHECK(roll.groups[1].draw == second);
	CHECK(objects.chosen == entries[2 + *PickVariant({ 1.f, 1.f, 1.f }, objects.draw)].name);

	// Condition 3 needs bit 3 of the mask; GamePrepareForStart's mask is 1.
	const std::vector<VariantEntry> conditioned {
		{ "a", "objects", 1.f, { 3 } },
		{ "b", "objects", 1.f, { 0 } },
		{ "c", "none", 1.f, { 3 } },
	};
	const auto masked = RollClientVariants(conditioned, 0xe0403b58, variantMarkersetMask);
	REQUIRE(masked.groups.size() == 1);
	CHECK(masked.groups[0].chosen == "b");
	CHECK(masked.markersets == std::vector<std::string> { "b" });
	const auto open = RollClientVariants(conditioned, 0xe0403b58, 0x9);
	CHECK(open.markersets.size() == 2);
}

TEST_CASE("the destructibles' markersets are the client's roll, or group \"none\" alone without it") {
	const std::vector<VariantEntry> entries {
		{ "zelems_1_design.Markerset", "none", 1.f, {} },
		{ "zelems_1_Smart_Objects_1.Markerset", "objects", 2.f, {} },
		{ "zelems_1_Smart_Objects_2.Markerset", "objects", 2.f, {} },
		{ "zelems_1_Smart_Objects_3.Markerset", "objects", 2.f, {} },
		{ "zelems_1_plain.Markerset", "", 1.f, {} },
		{ "zelems_1_Ai_Horde_1.Markerset", "Horde", 2.f, {} },
		{ "zelems_1_Ai_Horde_4.Markerset", "Horde", 5.f, {} },
		{ "zelems_1_masked.Markerset", "none", 1.f, { 3 } },
	};
	// With the client's roll: what the roll loads, picks included.
	const auto rolled = ClientDrawnMarkersets(entries, 0xe0403b58, variantMarkersetMask, true);
	CHECK(rolled == RollClientVariants(entries, 0xe0403b58, variantMarkersetMask).markersets);
	// Group "none" and one of each group (this list's draws are not 1-1's: it has only two groups).
	CHECK(rolled.size() == 4);
	CHECK(std::count_if(rolled.begin(), rolled.end(), [](const std::string& name) { return name.find("Smart_Objects") != std::string::npos; }) == 1);

	// Without it: only what the client loads whatever it rolls, in the Level's order (a "none" set the mask
	// leaves out is not loaded either), and no variant at all.
	const auto design = ClientDrawnMarkersets(entries, 0xe0403b58, variantMarkersetMask, false);
	CHECK(design == std::vector<std::string> { "zelems_1_design.Markerset", "zelems_1_plain.Markerset" });
	CHECK(ClientDrawnMarkersets(entries, 0, 0x9, false) ==
		std::vector<std::string> { "zelems_1_design.Markerset", "zelems_1_plain.Markerset", "zelems_1_masked.Markerset" });
}

namespace {
	// A Level's markerset entries from the server data, as Level::Load reads them; empty when absent.
	std::vector<VariantEntry> ServerEntries(const std::filesystem::path& data, const std::string& level) {
		pugi::xml_document document;
		const auto path = data / "serverdata" / "level" / (level + ".Level.xml");
		if (!document.load_file(path.c_str())) {
			return {};
		}
		std::vector<VariantEntry> entries;
		for (const auto& child : document.child("level").child("markersets").children("entry")) {
			MarkersetEntry entry;
			entry.Read(child);
			entries.push_back({ entry.name, entry.group, entry.weight, {} });
		}
		return entries;
	}

	std::vector<std::string> Chosen(const VariantRoll& roll) {
		std::vector<std::string> chosen;
		for (const auto& group : roll.groups) {
			chosen.push_back(group.chosen);
		}
		return chosen;
	}
}

// The server data's entries, with each level's GamePrepareForStart seed, give the picks the client's own
// assets give (roll_all.py), when DARKSPORE_DATA names the server's data folder.
TEST_CASE("the server data rolls 1-1, 1-2 and 1-3 as the client's assets do") {
	const char* dataFolder = std::getenv("DARKSPORE_DATA");
	if (!dataFolder) {
		MESSAGE("DARKSPORE_DATA is not set; skipped");
		return;
	}
	const std::filesystem::path data(dataFolder);
	const auto roll = [&data](const std::string& level) {
		return RollClientVariants(ServerEntries(data, level), utils::hash_id(level + "_ai_1.Markerset"));
	};

	CHECK(Chosen(roll("zelems_1")) == std::vector<std::string> {
		"zelems_1_AI_SpikeB2c.Markerset", "zelems_1_Obelisk_2.Markerset", "zelems_1_Smart_Objects_2.Markerset", "zelems_1_Ai_Horde_1.Markerset" });

	CHECK(Chosen(roll("zelems_3")) == std::vector<std::string> {
		"zelems_3_Ai_Spike_8c.Markerset", "zelems_3_Ai_Spike_3c.Markerset", "zelems_3_Ai_Spike_2c.Markerset", "zelems_3_Ai_Spike_1a.Markerset",
		"zelems_3_Ai_Spike_7a.Markerset", "zelems_3_Ai_Spike_6a.Markerset", "zelems_3_Ai_Spike_5c.Markerset", "zelems_3_Ai_Spike_4a.Markerset",
		"zelems_3_Obelisks_3.Markerset", "zelems_3_Smart_Objects_1.Markerset", "zelems_3_Ai_Horde_4.Markerset" });

	CHECK(Chosen(roll("nocturna_4")) == std::vector<std::string> {
		"nocturna_4_Smart_Objects_2.Markerset", "nocturna_4_AI_Spike_10a.Markerset", "nocturna_4_AI_Spike_11a.Markerset",
		"nocturna_4_AI_Spike_12c.Markerset", "nocturna_4_AI_Spike_13a.Markerset", "nocturna_4_Obelisk_2.Markerset",
		"nocturna_4_AI_Spike_9c.Markerset", "nocturna_4_AI_Spike_8b.Markerset", "nocturna_4_AI_Spike_1c.Markerset",
		"nocturna_4_AI_Spike_3b.Markerset", "nocturna_4_AI_Spike_2c.Markerset", "nocturna_4_AI_Spike_5a.Markerset",
		"nocturna_4_AI_Spike_4a.Markerset", "nocturna_4_AI_Spike_7c.Markerset", "nocturna_4_AI_Spike_6b.Markerset",
		"nocturna_4_Ai_horde_5.Markerset" });
}

TEST_CASE("a level's variant seeds are its ai_<attempt> names, the first the one always sent") {
	CHECK(LevelVariantSeed("zelems_1", 1) == utils::hash_id("zelems_1_ai_1.Markerset"));
	CHECK(LevelVariantSeed("zelems_1", 1) == 0xe0403b58);
	// From notes6/hordes/seeds.py (FNV-1 of the lowercase name, in Python).
	CHECK(LevelVariantSeed("zelems_3", 2) == 0xb50ddbd1);
	CHECK(LevelVariantSeed("nocturna_4", 7) == 0x0908d41d);
	CHECK(LevelVariantSeed("Darkspore_Tutorial_cryos_1", 1) == utils::hash_id("darkspore_tutorial_cryos_1_ai_1.markerset"));
}

TEST_CASE("the horde seed is the first attempt whose roll draws a horde, or nothing") {
	// Two groups; only one horde variant has a trigger. Each attempt's roll is the plain roll of its seed.
	const std::vector<VariantEntry> entries {
		{ "lvl_design.Markerset", "none", 1.f, {} },
		{ "lvl_Smart_Objects_1.Markerset", "objects", 1.f, {} },
		{ "lvl_Smart_Objects_2.Markerset", "objects", 1.f, {} },
		{ "lvl_Ai_Horde_1.Markerset", "Horde", 1.f, {} },
		{ "lvl_Ai_Horde_4.Markerset", "Horde", 3.f, {} },
	};
	const auto hasHorde = [](const std::string& name) { return name == "lvl_Ai_Horde_1.Markerset"; };
	const auto pick = PickHordeSeed(entries, "lvl", hasHorde);
	REQUIRE(pick.has_value());
	CHECK(pick->horde == "lvl_Ai_Horde_1.Markerset");
	CHECK(pick->seed == LevelVariantSeed("lvl", pick->attempt));
	const auto drawn = RollClientVariants(entries, pick->seed).markersets;
	CHECK(std::ranges::find(drawn, "lvl_Ai_Horde_1.Markerset") != drawn.end());
	// Every earlier attempt drew the empty variant.
	for (uint32_t attempt = 1; attempt < pick->attempt; ++attempt) {
		const auto earlier = RollClientVariants(entries, LevelVariantSeed("lvl", attempt)).markersets;
		CHECK(std::ranges::find(earlier, "lvl_Ai_Horde_4.Markerset") != earlier.end());
	}

	// No horde anywhere: nothing, after every attempt.
	size_t asked = 0;
	CHECK_FALSE(PickHordeSeed(entries, "lvl", [&asked](const std::string&) { ++asked; return false; }, 5).has_value());
	CHECK(asked == 5 * 3);
	// A group "none" markerset with a horde: the first attempt.
	const auto always = PickHordeSeed(entries, "lvl", [](const std::string& name) { return name == "lvl_design.Markerset"; });
	REQUIRE(always.has_value());
	CHECK(always->attempt == 1);
}

namespace {
	// Whether the server data's markerset holds a horde trigger: a SpawnPoint_HordeTrigger marker with a spawnTrigger.
	bool ServerMarkersetHasHorde(const std::filesystem::path& data, const std::string& name) {
		const auto folder = data / "serverdata" / "markerset";
		std::string wanted = name + ".xml";
		std::transform(wanted.begin(), wanted.end(), wanted.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		for (const auto& file : std::filesystem::directory_iterator(folder)) {
			std::string found = file.path().filename().string();
			std::transform(found.begin(), found.end(), found.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (found != wanted) {
				continue;
			}
			pugi::xml_document document;
			if (!document.load_file(file.path().c_str())) {
				return false;
			}
			for (const auto& marker : document.child("markerset").child("markers").children("entry")) {
				std::string noun = marker.child_value("nounDef");
				std::transform(noun.begin(), noun.end(), noun.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (noun == "spawnpoint_hordetrigger.noun" && marker.child("SharedComponentData").child("spawnTrigger")) {
					return true;
				}
			}
			return false;
		}
		return false;
	}
}

// Every campaign level's horde seed from the server data, against notes6/hordes/seeds.txt, which rolls the
// client's own Level and Markerset assets.
TEST_CASE("every campaign level gets a horde seed, the one the client's assets give") {
	const char* dataFolder = std::getenv("DARKSPORE_DATA");
	if (!dataFolder) {
		MESSAGE("DARKSPORE_DATA is not set; skipped");
		return;
	}
	const std::filesystem::path data(dataFolder);
	struct Expected {
		const char* level;
		uint32_t attempt;
		const char* horde;
	};
	const std::vector<Expected> expected {
		{ "zelems_1", 1, "zelems_1_Ai_Horde_1" }, { "zelems_3", 2, "zelems_3_Ai_Horde_3" },
		{ "nocturna_4", 7, "nocturna_4_Ai_horde_3" }, { "nocturna_1", 1, "nocturna_1_Ai_horde_4" },
		{ "verdanth_1", 1, "verdanth_1_AI_Horde_3" }, { "verdanth_3", 1, "verdanth_3_AI_Horde_2" },
		{ "zelems_2", 3, "zelems_2_Ai_Horde_2" }, { "zelems_4", 1, "zelems_4_Ai_Horde_2" },
		{ "cryos_4", 1, "cryos_4_AI_Horde_1" }, { "cryos_3", 1, "cryos_3_Ai_Horde_2" },
		{ "verdanth_2", 4, "verdanth_2_AI_Horde_1" }, { "verdanth_4", 2, "verdanth_4_AI_Horde_2" },
		{ "infinity_2", 3, "infinity_2_AI_Horde_1" }, { "infinity_3", 2, "infinity_3_AI_Horde_3" },
		{ "cryos_1", 1, "cryos_1_AI_Horde_2" }, { "cryos_2", 2, "cryos_2_AI_Horde_1" },
		{ "nocturna_3", 1, "nocturna_3_Ai_horde_3" }, { "nocturna_2", 4, "nocturna_2_Ai_horde_5" },
		{ "infinity_1", 2, "infinity_1_AI_Horde_3" }, { "infinity_4", 1, "infinity_4_AI_Horde_2" },
		{ "scaldron_2", 1, "scaldron_2_AI_Horde_3" }, { "scaldron_1", 1, "scaldron_1_AI_Horde_3" },
		{ "scaldron_3", 2, "scaldron_3_AI_Horde_3" }, { "scaldron_4", 1, "scaldron_4_AI_Horde_3" },
	};
	for (const auto& level : expected) {
		CAPTURE(level.level);
		const auto entries = ServerEntries(data, level.level);
		REQUIRE_FALSE(entries.empty());
		const auto pick = PickHordeSeed(entries, level.level, [&data](const std::string& name) { return ServerMarkersetHasHorde(data, name); });
		REQUIRE(pick.has_value());
		CHECK(pick->attempt == level.attempt);
		CHECK(utils::string_iequals(pick->horde, std::string(level.horde) + ".Markerset"));
	}
	// The tutorial has no horde group: nothing, so it keeps its first seed.
	const auto tutorial = ServerEntries(data, "Darkspore_Tutorial_cryos_1");
	CHECK_FALSE(PickHordeSeed(tutorial, "Darkspore_Tutorial_cryos_1", [&data](const std::string& name) { return ServerMarkersetHasHorde(data, name); }).has_value());
}
