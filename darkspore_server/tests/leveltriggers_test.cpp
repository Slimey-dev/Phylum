#include <doctest/doctest.h>

#include "game/levelevents.h"
#include "game/leveltriggers.h"

#include <pugixml.hpp>

#include <optional>
#include <string>
#include <vector>

using Game::LevelTriggerEvent;
using Game::LevelTriggerSpec;
using Game::LevelTriggers;
using Game::TriggerArea;
using Game::TriggerOccupant;
using Game::TriggerVolumeActivationType;

namespace {
	LevelTriggerSpec Sphere(TriggerVolumeActivationType activation, float radius = 10.f, float dwell = 0.f, bool onceOnly = false) {
		LevelTriggerSpec spec;
		spec.area = TriggerArea::Sphere(glm::vec3(0.f), radius);
		spec.activation = activation;
		spec.dwellSeconds = dwell;
		spec.onceOnly = onceOnly;
		spec.ownerId = 500;
		return spec;
	}

	TriggerOccupant Player(uint32_t id, int32_t slot, float x) {
		return { id, glm::vec3(x, 0.f, 0.f), 0.5f, slot };
	}

	TriggerOccupant Creature(uint32_t id, float x) {
		return { id, glm::vec3(x, 0.f, 0.f), 0.5f, -1 };
	}

	size_t Enters(const std::vector<LevelTriggerEvent>& events, uint32_t id) {
		return std::ranges::count_if(events, [id](const LevelTriggerEvent& event) { return event.enter && event.objectId == id; });
	}

	size_t Exits(const std::vector<LevelTriggerEvent>& events, uint32_t id) {
		return std::ranges::count_if(events, [id](const LevelTriggerEvent& event) { return !event.enter && event.objectId == id; });
	}

	// Records what a fire calls; the native callback answers as told.
	class RecordingHandler final : public Game::LevelTriggerHandler {
		public:
			std::optional<bool> nativeAnswer = true;
			bool luaAnswer = false;
			std::vector<std::string> calls;

			std::optional<bool> CallNative(const std::string& name, uint32_t, uint32_t) override {
				calls.push_back("native:" + name);
				return nativeAnswer;
			}

			void RaiseEvent(const std::string& event, uint32_t, uint32_t) override {
				calls.push_back("event:" + event);
			}

			bool CallLua(const std::string& name, uint32_t, uint32_t) override {
				calls.push_back("lua:" + name);
				return luaAnswer;
			}
	};
}

TEST_CASE("level trigger handles are numbers from 1 that resolve to their spec") {
	LevelTriggers triggers;
	const auto first = triggers.Add(Sphere(TriggerVolumeActivationType::AnyObject));
	const auto second = triggers.Add(Sphere(TriggerVolumeActivationType::Player));
	CHECK(first == 1);
	CHECK(second == 2);
	REQUIRE(triggers.Get(first));
	CHECK(triggers.Get(first)->ownerId == 500);
	CHECK(triggers.Remove(first));
	CHECK_FALSE(triggers.Get(first));
	CHECK(triggers.Count() == 1);
}

TEST_CASE("activation 0 enters and exits for any object, 1 for players only (0xa16130, 0xa161d0)") {
	LevelTriggers triggers;
	const auto any = triggers.Add(Sphere(TriggerVolumeActivationType::AnyObject));
	const auto players = triggers.Add(Sphere(TriggerVolumeActivationType::Player));

	auto events = triggers.Update({ Creature(10, 0.f), Player(20, 0, 1.f) }, 1, 0.25f);
	CHECK(Enters(events, 10) == 1);
	CHECK(Enters(events, 20) == 2);
	CHECK(std::ranges::count_if(events, [&](const LevelTriggerEvent& e) { return e.handle == players && e.objectId == 10; }) == 0);

	events = triggers.Update({}, 1, 0.25f);
	CHECK(Exits(events, 10) == 1);
	CHECK(Exits(events, 20) == 2);
	CHECK(std::ranges::count_if(events, [&](const LevelTriggerEvent& e) { return e.handle == any; }) == 2);
}

TEST_CASE("activation 2 enters for the first player in and exits for the last one out") {
	LevelTriggers triggers;
	triggers.Add(Sphere(TriggerVolumeActivationType::FirstPlayerIn));

	auto events = triggers.Update({ Player(1, 0, 0.f), Creature(9, 0.f) }, 2, 0.25f);
	CHECK(Enters(events, 1) == 1);
	CHECK(Enters(events, 9) == 0);

	events = triggers.Update({ Player(1, 0, 0.f), Player(2, 1, 1.f) }, 2, 0.25f);
	CHECK(Enters(events, 2) == 0);

	events = triggers.Update({ Player(2, 1, 1.f) }, 2, 0.25f);
	CHECK(Exits(events, 1) == 0);

	events = triggers.Update({}, 2, 0.25f);
	CHECK(Exits(events, 2) == 1);
}

TEST_CASE("activation 3 waits for every player, and any player leaving exits") {
	LevelTriggers triggers;
	triggers.Add(Sphere(TriggerVolumeActivationType::AllPlayers));

	auto events = triggers.Update({ Player(1, 0, 0.f), Player(2, 1, 50.f) }, 2, 0.25f);
	CHECK(events.empty());

	events = triggers.Update({ Player(1, 0, 0.f), Player(2, 1, 1.f) }, 2, 0.25f);
	CHECK(Enters(events, 2) == 1);
	CHECK(Enters(events, 1) == 0);

	events = triggers.Update({ Player(2, 1, 1.f) }, 2, 0.25f);
	CHECK(Exits(events, 1) == 1);

	// One player in the game is every player
	LevelTriggers solo;
	solo.Add(Sphere(TriggerVolumeActivationType::AllPlayers));
	CHECK(Enters(solo.Update({ Player(1, 0, 0.f) }, 1, 0.25f), 1) == 1);
}

TEST_CASE("a 2 s dwell enters only after 2 s inside, and its exit fires only once the dwell ran out") {
	LevelTriggers triggers;
	triggers.Add(Sphere(TriggerVolumeActivationType::FirstPlayerIn, 10.f, 2.f));

	CHECK(triggers.Update({ Player(1, 0, 0.f) }, 1, 0.25f).empty());
	for (int tick = 0; tick < 7; ++tick) {
		CHECK(triggers.Update({ Player(1, 0, 0.f) }, 1, 0.25f).empty());
	}
	auto events = triggers.Update({ Player(1, 0, 0.f) }, 1, 0.25f);
	CHECK(Enters(events, 1) == 1);
	CHECK(triggers.Update({ Player(1, 0, 0.f) }, 1, 0.25f).empty());

	events = triggers.Update({}, 1, 0.25f);
	CHECK(Exits(events, 1) == 1);

	// Out before the dwell ends: no enter, no exit, and coming back starts again.
	LevelTriggers early;
	early.Add(Sphere(TriggerVolumeActivationType::FirstPlayerIn, 10.f, 2.f));
	early.Update({ Player(1, 0, 0.f) }, 1, 0.25f);
	early.Update({ Player(1, 0, 0.f) }, 1, 1.f);
	CHECK(early.Update({}, 1, 0.25f).empty());
	early.Update({ Player(1, 0, 0.f) }, 1, 0.25f);
	CHECK(early.Update({ Player(1, 0, 0.f) }, 1, 1.f).empty());
	CHECK(Enters(early.Update({ Player(1, 0, 0.f) }, 1, 1.f), 1) == 1);
}

TEST_CASE("an object that is gone exits the triggers it was in") {
	LevelTriggers triggers;
	triggers.Add(Sphere(TriggerVolumeActivationType::Player));
	triggers.Update({ Player(1, 0, 0.f) }, 1, 0.25f);
	const auto events = triggers.OnObjectRemoved(1, -1);
	CHECK(Exits(events, 1) == 1);
	CHECK(triggers.OnObjectRemoved(1, 0).empty());
}

TEST_CASE("a fire runs the native callback, then the event, then the Lua callback, as 0xa15fb0") {
	LevelTriggers triggers;
	auto spec = Sphere(TriggerVolumeActivationType::FirstPlayerIn);
	spec.enter = { "HordeTrigger_OnEnterPlayer", "horde triggered", "nTutorial.main" };
	const auto handle = triggers.Add(spec);

	RecordingHandler handler;
	triggers.Fire({ handle, 1, true }, handler);
	CHECK(handler.calls == std::vector<std::string> { "native:HordeTrigger_OnEnterPlayer", "event:horde triggered", "lua:nTutorial.main" });
	CHECK(triggers.HasFired(handle));
}

TEST_CASE("a native callback that declines raises no event, and leaves the trigger unfired") {
	LevelTriggers triggers;
	auto spec = Sphere(TriggerVolumeActivationType::FirstPlayerIn, 10.f, 0.f, true);
	spec.enter = { "HordeTrigger_OnEnterPlayer", "horde triggered", "" };
	const auto handle = triggers.Add(spec);

	RecordingHandler handler;
	handler.nativeAnswer = false;
	triggers.Fire({ handle, 1, true }, handler);
	CHECK(handler.calls == std::vector<std::string> { "native:HordeTrigger_OnEnterPlayer" });
	CHECK_FALSE(triggers.HasFired(handle));
}

TEST_CASE("without a native callback the event is raised and a once-only trigger is spent") {
	LevelTriggers triggers;
	// The 1-1 boss trigger: no onEnter, the "boss triggered" event and the tutorial script.
	auto spec = Sphere(TriggerVolumeActivationType::FirstPlayerIn, 60.f, 2.f, true);
	spec.enter = { "", "boss triggered", "nTutorial_SoloSupportUnlock.main" };
	const auto handle = triggers.Add(spec);

	RecordingHandler handler;
	triggers.Fire({ handle, 1, true }, handler);
	CHECK(handler.calls == std::vector<std::string> { "event:boss triggered", "lua:nTutorial_SoloSupportUnlock.main" });
	CHECK(triggers.HasFired(handle));

	handler.calls.clear();
	triggers.Fire({ handle, 1, true }, handler);
	triggers.Fire({ handle, 1, false }, handler);
	CHECK(handler.calls.empty());
}

TEST_CASE("an unknown native name counts as no callback, and a Lua answer counts only alone") {
	LevelTriggers triggers;
	auto spec = Sphere(TriggerVolumeActivationType::AnyObject, 10.f, 0.f, true);
	spec.enter = { "NoSuchCallback", "", "Script.run" };
	const auto handle = triggers.Add(spec);

	RecordingHandler handler;
	handler.nativeAnswer = std::nullopt;
	handler.luaAnswer = true;
	triggers.Fire({ handle, 1, true }, handler);
	CHECK(triggers.HasFired(handle));
}

namespace {
	Game::TriggerVolumeData ReadVolume(const std::string& body) {
		pugi::xml_document document;
		REQUIRE(document.load_string(("<triggerVolume>" + body + "</triggerVolume>").c_str()));
		Game::TriggerVolumeData volume;
		volume.Read(document.child("triggerVolume"));
		return volume;
	}
}

TEST_CASE("a box trigger takes the data's full sizes and turns with its marker (0xa16f40)") {
	// A horde gate: 15 wide, 1 long and 1 high.
	const auto gate = ReadVolume("<shape>1</shape><boxWidth>15</boxWidth><boxLength>1</boxLength><boxHeight>1</boxHeight>");
	const auto straight = Game::LevelTriggerArea(gate, glm::vec3(0.f), glm::vec3(0.f));
	CHECK(straight.Touches(glm::vec3(7.f, 0.f, 0.f), 0.f));
	CHECK_FALSE(straight.Touches(glm::vec3(8.f, 0.f, 0.f), 0.f));
	CHECK_FALSE(straight.Touches(glm::vec3(0.f, 1.f, 0.f), 0.f));

	const auto turned = Game::LevelTriggerArea(gate, glm::vec3(0.f), glm::vec3(0.f, 0.f, 90.f));
	CHECK(turned.Touches(glm::vec3(0.f, 7.f, 0.f), 0.f));
	CHECK_FALSE(turned.Touches(glm::vec3(7.f, 0.f, 0.f), 0.f));

	// Horde 2's trigger is 60 x 40: its area record reaches sqrt(60^2 + 40^2) (0x9fae10).
	const auto horde = ReadVolume("<shape>1</shape><boxWidth>60</boxWidth><boxLength>40</boxLength><boxHeight>20</boxHeight>");
	CHECK(Game::SpawnTriggerReach(horde) == doctest::Approx(72.111f));
	const auto sphere = ReadVolume("<shape>0</shape><sphereRadius>15</sphereRadius>");
	CHECK(Game::SpawnTriggerReach(sphere) == doctest::Approx(15.f));
}

TEST_CASE("a level event reaches the listeners of its own markerset only, whatever the case") {
	Game::LevelEvents events;
	events.AddListener("zelems_1_Ai_Horde_1.Markerset", 1, { "horde triggered", "CloseDoor" });
	events.AddListener("zelems_1_Ai_Horde_1.Markerset", 1, { "horde complete", "OpenDoor" });
	events.AddListener("zelems_1_Ai_Horde_1.Markerset", 2, { "horde triggered", "HordeSpawner_Register" });
	events.AddListener("zelems_1_Ai_Horde_2.Markerset", 3, { "horde triggered", "CloseDoor" });

	const auto calls = events.Raise("zelems_1_Ai_Horde_1.Markerset", "Horde Triggered");
	REQUIRE(calls.size() == 2);
	CHECK(calls[0].markerId == 1);
	CHECK(calls[0].callback == "CloseDoor");
	CHECK(calls[1].markerId == 2);
	CHECK(calls[1].callback == "HordeSpawner_Register");

	CHECK(events.Raise("zelems_1_Ai_Horde_1.Markerset", "boss triggered").empty());
	CHECK(events.Raise("zelems_1_Ai_Horde_1.Markerset", "").empty());
	CHECK(events.Count() == 4);
}

TEST_CASE("spike points inside a horde or boss trigger's area are dropped, as 0x9fd490") {
	// Horde 1's 15 m sphere, the boss's 60 m one, and a horde marker without a spawnTrigger
	const std::string xml =
		"<markerset><markers>"
			"<entry><markerId>1</markerId><nounDef>SpawnPoint_HordeTrigger.Noun</nounDef>"
				"<pos><x>592.49402</x><y>11.32509</y><z>10.02104</z></pos>"
				"<SharedComponentData><spawnTrigger><triggerVolume><shape>0</shape><sphereRadius>15</sphereRadius>"
				"</triggerVolume></spawnTrigger></SharedComponentData></entry>"
			"<entry><markerId>2</markerId><nounDef>SpawnPoint_DirectorBoss.Noun</nounDef>"
				"<pos><x>948.3736</x><y>674.00891</y><z>0.088</z></pos>"
				"<SharedComponentData><spawnTrigger><triggerVolume><shape>0</shape><sphereRadius>60</sphereRadius>"
				"</triggerVolume></spawnTrigger></SharedComponentData></entry>"
			"<entry><markerId>3</markerId><nounDef>SpawnPoint_HordeTrigger.Noun</nounDef>"
				"<pos><x>0</x><y>0</y><z>0</z></pos></entry>"
			"<entry><markerId>4</markerId><nounDef>SpawnPoint_DirectorSpike.Noun</nounDef>"
				"<pos><x>0</x><y>0</y><z>0</z></pos></entry>"
		"</markers></markerset>";
	pugi::xml_document document;
	REQUIRE(document.load_string(xml.c_str()));
	Game::Markerset markerset;
	markerset.Read(document.child("markerset"));

	const auto areas = Game::SpawnTriggerAreas(markerset);
	REQUIRE(areas.size() == 2);
	CHECK(areas[0].radius == 15.f);
	CHECK(areas[1].radius == 60.f);

	// zelems_1_AI_SpikeA3's two points lie 9.2 and 7.4 m from Horde 1's trigger
	CHECK(Game::InSpawnTriggerArea(glm::vec3(589.55743f, 2.615f, 10.01896f), areas));
	CHECK(Game::InSpawnTriggerArea(glm::vec3(598.67029f, 7.2518f, 10.02202f), areas));
	CHECK_FALSE(Game::InSpawnTriggerArea(glm::vec3(620.f, 11.f, 10.f), areas));
	CHECK(Game::InSpawnTriggerArea(glm::vec3(948.f, 720.f, 0.f), areas));
	CHECK_FALSE(Game::InSpawnTriggerArea(glm::vec3(0.f, 0.f, 0.f), areas));
}
