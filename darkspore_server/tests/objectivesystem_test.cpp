// Include
#include "game/killtally.h"
#include "game/level.h"
#include "game/levelclock.h"
#include "game/objectivesystem.h"
#include "utils/functions.h"

#include <doctest/doctest.h>

#include <pugixml.hpp>

#include <bit>
#include <string>
#include <vector>

using namespace Game;

namespace {
	constexpr double all = ObjectiveSystem::allPlayers;

	ObjectiveDefinition Definition(const std::string& name, uint32_t handledEvents = 0, bool group = true) {
		ObjectiveDefinition definition;
		definition.id = utils::hash_id(name);
		definition.name = name;
		definition.handledEvents = handledEvents;
		definition.groupObjective = group;
		definition.progressVoiceOver = utils::hash_id("vo_ship_obelisk_accessed");
		return definition;
	}

	// One running objective, TouchAllObelisks.
	struct Running {
		ObjectiveSystem system;
		uint32_t id = utils::hash_id("TouchAllObelisks");

		Running() {
			system.Define(Definition("TouchAllObelisks", ObjectiveEvents::TouchedObelisk));
			system.Start(id);
		}
	};
}

TEST_CASE("objective ids are the hashes of their registered names") {
	CHECK(utils::hash_id("FinishLevelQuickly") == 0xff9733ee);
	CHECK(utils::hash_id("DefeatAllMonsters") == 0xa28485cc);
	CHECK(utils::hash_id("TouchAllObelisks") == 0x61c07561);
	CHECK(utils::hash_id("DontUseHealthObelisks") == 0x79278139);
	CHECK(utils::hash_id("StayAlive") == 0x6d26f97d);
}

TEST_CASE("a second registration of an objective is ignored") {
	ObjectiveSystem system;
	auto first = Definition("StayAlive", ObjectiveEvents::Death, false);
	CHECK(system.Define(first));
	auto second = Definition("StayAlive", 0, true);
	CHECK_FALSE(system.Define(second));
	REQUIRE(system.FindByName("StayAlive"));
	CHECK(system.FindByName("StayAlive")->handledEvents == ObjectiveEvents::Death);
	CHECK_FALSE(system.FindByName("StayAlive")->groupObjective);
}

TEST_CASE("only known objectives start, once each, and five at most") {
	ObjectiveSystem system;
	CHECK_FALSE(system.Start(utils::hash_id("Unknown")));

	const std::vector<std::string> names { "A", "B", "C", "D", "E", "F" };
	for (const auto& name : names) {
		system.Define(Definition(name));
	}
	CHECK(system.Start(utils::hash_id("A")));
	CHECK_FALSE(system.Start(utils::hash_id("A")));
	for (const auto& name : { "B", "C", "D", "E" }) {
		CHECK(system.Start(utils::hash_id(name)));
	}
	CHECK_FALSE(system.Start(utils::hash_id("F")));
	REQUIRE(system.GetRunning().size() == ObjectiveSystem::mostRunning);
	CHECK(system.GetRunning().front() == utils::hash_id("A"));

	const auto record = system.GetRecord(utils::hash_id("C"));
	REQUIRE(record);
	CHECK(record->id == utils::hash_id("C"));
	CHECK(record->state == std::array<uint8_t, 4> { 0, 0, 0, 0 });
}

TEST_CASE("kAllPlayers writes the slot of all four players") {
	Running running;
	CHECK(running.system.SetInt(running.id, all, 1, 3));
	for (int player = 0; player < 4; ++player) {
		CHECK(running.system.GetInt(running.id, player, 1) == 3);
	}
}

TEST_CASE("one player's write leaves the others alone") {
	Running running;
	CHECK(running.system.SetInt(running.id, 2, 0, 7));
	CHECK(running.system.GetInt(running.id, 2, 0) == 7);
	CHECK(running.system.GetInt(running.id, 0, 0) == 0);
	CHECK(running.system.GetInt(running.id, 3, 0) == 0);
}

TEST_CASE("a slot or player out of range writes nothing and reads 0") {
	Running running;
	CHECK_FALSE(running.system.SetInt(running.id, 0, 3, 5));
	CHECK_FALSE(running.system.SetInt(running.id, 0, -1, 5));
	CHECK_FALSE(running.system.SetInt(running.id, 4, 0, 5));
	CHECK_FALSE(running.system.SetInt(running.id, 254, 0, 5));
	CHECK(running.system.GetInt(running.id, 0, 3) == 0);
	CHECK(running.system.GetInt(running.id, 7, 0) == 0);
	for (int player = 0; player < 4; ++player) {
		for (int slot = 0; slot < 3; ++slot) {
			CHECK(running.system.GetInt(running.id, player, slot) == 0);
		}
	}
	// An objective that is not running has no slots.
	CHECK_FALSE(running.system.SetInt(utils::hash_id("StayAlive"), 0, 0, 1));
}

TEST_CASE("the player is the low byte of the rounded number, as the client keeps it") {
	Running running;
	// 256 is player 0 (0xa05e70: & 0xff); 255.4 rounds to kAllPlayers.
	CHECK(running.system.SetInt(running.id, 256, 0, 9));
	CHECK(running.system.GetInt(running.id, 0, 0) == 9);
	CHECK(running.system.SetInt(running.id, 255.4, 1, 4));
	CHECK(running.system.GetInt(running.id, 3, 1) == 4);
}

TEST_CASE("an int value is rounded to the nearest, halves to even") {
	Running running;
	running.system.SetInt(running.id, 0, 0, 33.33);
	CHECK(running.system.GetInt(running.id, 0, 0) == 33);
	running.system.SetInt(running.id, 0, 0, 94.9999);
	CHECK(running.system.GetInt(running.id, 0, 0) == 95);
	running.system.SetInt(running.id, 0, 0, 2.5);
	CHECK(running.system.GetInt(running.id, 0, 0) == 2);
	running.system.SetInt(running.id, 0, 0, -1.5);
	CHECK(running.system.GetInt(running.id, 0, 0) == -2);
}

TEST_CASE("kAllPlayers reads player 0") {
	Running running;
	running.system.SetInt(running.id, 0, 2, 11);
	running.system.SetInt(running.id, 1, 2, 22);
	CHECK(running.system.GetInt(running.id, all, 2) == 11);
}

TEST_CASE("the float setter ignores kAllPlayers, as the client's tests player < 4 first") {
	Running running;
	CHECK_FALSE(running.system.SetFloat(running.id, all, 0, 1.5f));
	CHECK(running.system.GetFloat(running.id, 0, 0) == 0.f);
	CHECK(running.system.SetFloat(running.id, 1, 0, 1.5f));
	CHECK(running.system.GetFloat(running.id, 1, 0) == 1.5f);
	// The float's bits share the int slot.
	CHECK(running.system.GetInt(running.id, 1, 0) == std::bit_cast<int32_t>(1.5f));
}

TEST_CASE("GUIDs share the int slots") {
	Running running;
	CHECK(running.system.SetGUID(running.id, all, 0, 0xDEADBEEF));
	CHECK(running.system.GetGUID(running.id, 3, 0) == 0xDEADBEEF);
	CHECK(running.system.GetInt(running.id, 3, 0) == std::bit_cast<int32_t>(0xDEADBEEFu));
}

TEST_CASE("an event has eight slots; an unknown event or slot reads 0 and writes nothing") {
	ObjectiveSystem system;
	const auto event = system.CreateEvent(ObjectiveEvents::Death);
	CHECK(event != 0);
	CHECK(system.HasEvent(event));
	CHECK(system.GetEventType(event) == ObjectiveEvents::Death);

	CHECK(system.SetEventGUID(event, 1, 42));
	CHECK(system.SetEventGUID(event, 7, 43));
	CHECK(system.GetEventGUID(event, 1) == 42);
	CHECK(system.GetEventGUID(event, 7) == 43);
	CHECK_FALSE(system.SetEventGUID(event, 8, 44));
	CHECK(system.GetEventGUID(event, 8) == 0);

	CHECK(system.SetEventFloat(event, 3, 12.5f));
	CHECK(system.GetEventFloat(event, 3) == 12.5f);
	CHECK(system.SetEventInt(event, 2, 6.4));
	CHECK(system.GetEventInt(event, 2) == 6);

	CHECK_FALSE(system.SetEventGUID(event + 100, 1, 1));
	CHECK(system.GetEventGUID(event + 100, 1) == 0);
	CHECK(system.GetEventType(event + 100) == 0);

	CHECK(system.DestroyEvent(event));
	CHECK_FALSE(system.HasEvent(event));
	CHECK(system.GetEventGUID(event, 1) == 0);
	CHECK(system.CreateEvent(ObjectiveEvents::Death) != event);
}

TEST_CASE("an event goes to the running objectives that handle its type, in start order") {
	ObjectiveSystem system;
	system.Define(Definition("FinishLevelQuickly"));
	system.Define(Definition("DefeatAllMonsters", ObjectiveEvents::FullClear | ObjectiveEvents::Death));
	system.Define(Definition("TouchAllObelisks", ObjectiveEvents::TouchedObelisk));
	system.Define(Definition("StayAlive", ObjectiveEvents::Death, false));
	system.Define(Definition("NotStarted", ObjectiveEvents::Death));
	for (const auto& name : { "FinishLevelQuickly", "DefeatAllMonsters", "TouchAllObelisks", "StayAlive" }) {
		system.Start(utils::hash_id(name));
	}

	CHECK(system.GetHandlers(ObjectiveEvents::Death) == std::vector<uint32_t> { utils::hash_id("DefeatAllMonsters"), utils::hash_id("StayAlive") });
	CHECK(system.GetHandlers(ObjectiveEvents::TouchedObelisk) == std::vector<uint32_t> { utils::hash_id("TouchAllObelisks") });
	CHECK(system.GetHandlers(ObjectiveEvents::Heal).empty());
}

TEST_CASE("an update carries the player's data, in progress, with the progress voiceover only when shown") {
	Running running;
	running.system.SetInt(running.id, all, 0, 1);
	running.system.SetInt(running.id, all, 1, 3);
	running.system.SetInt(running.id, all, 2, 2);
	running.system.SetInt(running.id, 1, 2, 9);

	const auto shown = running.system.MakeUpdate(running.id, all, true);
	REQUIRE(shown);
	CHECK(shown->id == running.id);
	CHECK(shown->player == 0xFF);
	CHECK(shown->state == 0);
	CHECK(shown->show);
	CHECK(shown->voiceover == utils::hash_id("vo_ship_obelisk_accessed"));
	// Player 0's data for kAllPlayers.
	CHECK(shown->data == std::array<int32_t, 3> { 1, 3, 2 });

	const auto quiet = running.system.MakeUpdate(running.id, 1, false);
	REQUIRE(quiet);
	CHECK(quiet->player == 1);
	CHECK(quiet->voiceover == 0);
	CHECK(quiet->data == std::array<int32_t, 3> { 1, 3, 9 });

	CHECK_FALSE(running.system.MakeUpdate(running.id, 4, true));
	CHECK_FALSE(running.system.MakeUpdate(utils::hash_id("StayAlive"), 0, true));
}

TEST_CASE("medals go into the record's state per player") {
	Running running;
	running.system.SetState(running.id, 0, ObjectiveStatus::Gold);
	running.system.SetState(running.id, 2, ObjectiveStatus::Bronze);
	running.system.SetState(running.id, 4, ObjectiveStatus::Silver);
	CHECK(running.system.GetState(running.id, 0) == ObjectiveStatus::Gold);
	CHECK(running.system.GetState(running.id, 1) == ObjectiveStatus::InProgress);
	CHECK(running.system.GetState(running.id, 2) == ObjectiveStatus::Bronze);

	const auto records = running.system.GetRecords();
	REQUIRE(records.size() == 1);
	CHECK(records[0].state == std::array<uint8_t, 4> { 4, 0, 2, 0 });
}

TEST_CASE("a level gets FinishLevelQuickly first, then its list in order, five at most") {
	const std::vector<std::string> list { "DestroyAllDestructables", "DefeatAllMonsters", "LootCrystals",
		"TouchAllObelisks", "DontUseHealthObelisks", "StayAlive" };

	// As for 1-1: no destructibles and no quest crystals yet.
	const auto choice = ChooseLevelObjectives(list, [](const std::string& name) -> std::optional<std::string> {
		if (name == "DestroyAllDestructables" || name == "LootCrystals") {
			return "cannot run yet";
		}
		return std::nullopt;
	});
	CHECK(choice.chosen == std::vector<std::string> { "FinishLevelQuickly", "DefeatAllMonsters", "TouchAllObelisks",
		"DontUseHealthObelisks", "StayAlive" });
	REQUIRE(choice.skipped.size() == 2);
	CHECK(choice.skipped[0].first == "DestroyAllDestructables");
	CHECK(choice.skipped[1].first == "LootCrystals");

	// With nothing skipped, the list is cut at five.
	const auto full = ChooseLevelObjectives(list, nullptr);
	CHECK(full.chosen == std::vector<std::string> { "FinishLevelQuickly", "DestroyAllDestructables", "DefeatAllMonsters",
		"LootCrystals", "TouchAllObelisks" });

	// A level that lists FinishLevelQuickly itself does not get it twice.
	const auto twice = ChooseLevelObjectives({ "finishlevelquickly", "StayAlive" }, nullptr);
	CHECK(twice.chosen == std::vector<std::string> { "FinishLevelQuickly", "StayAlive" });
}

TEST_CASE("a LevelObjectives asset gives its objective names, not its affixes") {
	const std::string xml = R"(<?xml version="1.0"?>
		<levelobjectives>
			<objective>
				<entry><name>DefeatAllMonsters</name></entry>
				<entry><name>StayAlive</name></entry>
			</objective>
			<positiveAffix>
				<entry><name>EnemyPeriodicStun</name></entry>
			</positiveAffix>
		</levelobjectives>)";
	pugi::xml_document document;
	REQUIRE(document.load_string(xml.c_str()));
	CHECK(ReadLevelObjectiveNames(document.child("levelobjectives")) == std::vector<std::string> { "DefeatAllMonsters", "StayAlive" });
}

TEST_CASE("the level clock counts from the first start and stops at the first freeze") {
	LevelClock clock;
	CHECK(clock.ElapsedMs(5'000) == 0);
	clock.Freeze(5'000);
	CHECK_FALSE(clock.IsFrozen());

	clock.Start(10'000);
	clock.Start(20'000);
	CHECK(clock.ElapsedMs(10'000) == 0);
	CHECK(clock.ElapsedMs(70'500) == 60'500);

	clock.Freeze(100'000);
	clock.Freeze(200'000);
	CHECK(clock.IsFrozen());
	CHECK(clock.ElapsedMs(500'000) == 90'000);
}

TEST_CASE("kill percent is what died of the director's spawns") {
	KillTally tally;
	CHECK(tally.GetKillFraction() == 0.f);

	for (uint32_t id = 1; id <= 4; ++id) {
		tally.AddSpawn(id);
	}
	// A death that is not a counted spawn (a summon, a hero) changes nothing.
	tally.OnDeath(99);
	CHECK(tally.GetKillFraction() == 0.f);

	tally.OnDeath(1);
	tally.OnDeath(1);
	CHECK(tally.GetKillFraction() == doctest::Approx(0.25f));
	tally.OnDeath(2);
	tally.OnDeath(3);
	CHECK(tally.GetKillFraction() == doctest::Approx(0.75f));

	tally.OnRevived(3);
	CHECK(tally.GetKillFraction() == doctest::Approx(0.5f));

	// A spawn removed alive no longer counts.
	tally.OnRemoved(4);
	CHECK(tally.GetKillFraction() == doctest::Approx(2.f / 3.f));

	// A spawn that dies before it is added again stays killed.
	tally.AddSpawn(1);
	CHECK(tally.GetKilled() == 2);
}
