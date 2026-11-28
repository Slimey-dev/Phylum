
// Include
#include "game/level.h"

#include <doctest/doctest.h>

#include <pugixml.hpp>

#include <format>
#include <string>

namespace {
	// A teleporter marker as recap_parser writes it, with its data under the given node name.
	Game::Marker ReadTeleporterMarker(const std::string& componentNode) {
		const std::string xml =
			"<entry>"
				"<markerName>SecurityTeleporter.Noun-5</markerName>"
				"<markerId>1432124960</markerId>"
				"<nounDef>SecurityTeleporter.Noun</nounDef>"
				"<" + componentNode + ">"
					"<teleporter>"
						"<destinationMarkerId>1104450085</destinationMarkerId>"
						"<deferTriggerCreation>false</deferTriggerCreation>"
					"</teleporter>"
					"<interactable>"
						"<interactableAbility>OpenChest</interactableAbility>"
						"<numUsesAllowed>1</numUsesAllowed>"
					"</interactable>"
				"</" + componentNode + ">"
			"</entry>";

		pugi::xml_document document;
		REQUIRE(document.load_string(xml.c_str()));

		Game::Marker marker;
		marker.Read(document.child("entry"));
		return marker;
	}
}

TEST_CASE("a marker reads its teleporter and interactable from SharedComponentData") {
	const auto marker = ReadTeleporterMarker("SharedComponentData");
	REQUIRE(marker.GetTeleporterData());
	CHECK(marker.GetTeleporterData()->GetDestinationId() == 1104450085);
	CHECK(marker.GetInteractableData());
}

TEST_CASE("a marker still reads the older componentData node") {
	const auto marker = ReadTeleporterMarker("componentData");
	REQUIRE(marker.GetTeleporterData());
	CHECK(marker.GetTeleporterData()->GetDestinationId() == 1104450085);
}

namespace {
	// A director spawn point marker, with the given spawnPointDef body (empty for none).
	Game::Marker ReadSpawnPointMarker(const std::string& spawnPointDef) {
		const std::string xml =
			"<entry>"
				"<markerName>SpawnPoint_DirectorSpike.Noun</markerName>"
				"<markerId>1494824854</markerId>"
				"<nounDef>SpawnPoint_DirectorSpike.Noun</nounDef>"
				"<SharedComponentData>" + spawnPointDef + "</SharedComponentData>"
			"</entry>";

		pugi::xml_document document;
		REQUIRE(document.load_string(xml.c_str()));

		Game::Marker marker;
		marker.Read(document.child("entry"));
		return marker;
	}

	pugi::xml_node LoadNode(pugi::xml_document& document, const std::string& xml, const char* name) {
		REQUIRE(document.load_string(xml.c_str()));
		return document.child(name);
	}
}

TEST_CASE("a marker reads its spawn section and spike flag from spawnPointDef") {
	const auto marker = ReadSpawnPointMarker(
		"<spawnPointDef><sectionType>1</sectionType><activatesSpike>false</activatesSpike></spawnPointDef>");
	CHECK(marker.GetSpawnSection() == 1);
	CHECK_FALSE(marker.ActivatesSpike());

	// A missing field keeps the nouns' default
	const auto sectionOnly = ReadSpawnPointMarker("<spawnPointDef><sectionType>2</sectionType></spawnPointDef>");
	CHECK(sectionOnly.GetSpawnSection() == 2);
	CHECK(sectionOnly.ActivatesSpike());
}

TEST_CASE("a marker without spawnPointDef is in any section and activates spikes") {
	const auto marker = ReadSpawnPointMarker("");
	CHECK(marker.GetSpawnSection() == 3);
	CHECK(marker.ActivatesSpike());

	const auto empty = ReadSpawnPointMarker("<spawnPointDef />");
	CHECK(empty.GetSpawnSection() == 3);
	CHECK(empty.ActivatesSpike());
}

TEST_CASE("a markerset reads the group and weight after its markers") {
	pugi::xml_document document;
	Game::Markerset markerset;
	markerset.Read(LoadNode(document,
		"<markerset><markers /><group>AI_SpikeB2</group><weight>2.00000</weight></markerset>", "markerset"));
	CHECK(markerset.GetGroup() == "AI_SpikeB2");
	CHECK(markerset.GetWeight() == 2.f);

	pugi::xml_document bareDocument;
	Game::Markerset bare;
	bare.Read(LoadNode(bareDocument, "<markerset><markers /></markerset>", "markerset"));
	CHECK(bare.GetGroup().empty());
	CHECK(bare.GetWeight() == 1.f);
}

TEST_CASE("a level's markerset entry has its own group and weight, else the markerset's, else none and 1") {
	pugi::xml_document markersetDocument;
	Game::Markerset markerset;
	markerset.Read(LoadNode(markersetDocument,
		"<markerset><markers /><group>Horde</group><weight>5.00000</weight></markerset>", "markerset"));

	pugi::xml_document own;
	Game::MarkersetEntry entry;
	entry.Read(LoadNode(own,
		"<entry><markersetAsset>zelems_1_Ai_Horde_1.Markerset</markersetAsset><group>Horde</group><weight>2</weight></entry>", "entry"),
		&markerset);
	CHECK(entry.name == "zelems_1_Ai_Horde_1.Markerset");
	CHECK(entry.group == "Horde");
	CHECK(entry.weight == 2.f);

	pugi::xml_document fromMarkerset;
	Game::MarkersetEntry inherited;
	inherited.Read(LoadNode(fromMarkerset, "<entry><markersetAsset>zelems_1_Ai_Horde_4.Markerset</markersetAsset></entry>", "entry"),
		&markerset);
	CHECK(inherited.group == "Horde");
	CHECK(inherited.weight == 5.f);

	pugi::xml_document bareDocument;
	Game::MarkersetEntry bare;
	bare.Read(LoadNode(bareDocument, "<entry><markersetAsset>zelems_1_default.Markerset</markersetAsset></entry>", "entry"));
	CHECK(bare.group.empty());
	CHECK(bare.weight == 1.f);
}

namespace {
	// The horde markers of zelems_1_Ai_Horde_1 and _2, as the export writes them.
	constexpr const char* hordeMarkers =
		"<markerset><markers>"
			"<entry>"
				"<markerName>SpawnPoint_HordeTrigger.Noun-1</markerName><markerId>2244983668</markerId>"
				"<nounDef>SpawnPoint_HordeTrigger.Noun</nounDef>"
				"<pos><x>592.49402</x><y>11.32509</y><z>10.02104</z></pos>"
				"<SharedComponentData><spawnTrigger><triggerVolume>"
					"<onEnter>HordeTrigger_OnEnterPlayer</onEnter>"
					"<events><onEnterEvent>horde triggered</onEnterEvent></events>"
					"<shape>0</shape><timeToActivate>0.00000</timeToActivate><triggerOnceOnly>true</triggerOnceOnly>"
					"<triggerActivationType>2</triggerActivationType>"
					"<boxWidth>1.00000</boxWidth><boxLength>1.00000</boxLength><boxHeight>1.00000</boxHeight>"
					"<sphereRadius>15.00000</sphereRadius><serverOnly>false</serverOnly>"
				"</triggerVolume><deathEvent>horde complete</deathEvent><challengeOverride>0</challengeOverride><waveOverride>0</waveOverride>"
				"</spawnTrigger></SharedComponentData>"
			"</entry>"
			"<entry>"
				"<markerName>SpawnPoint_HordeTrigger.Noun</markerName><markerId>2142467792</markerId>"
				"<nounDef>SpawnPoint_HordeTrigger.Noun</nounDef>"
				"<pos><x>-533.6</x><y>561.5</y><z>0.1</z></pos>"
				"<SharedComponentData><spawnTrigger><triggerVolume>"
					"<shape>1</shape><triggerOnceOnly>true</triggerOnceOnly><triggerActivationType>3</triggerActivationType>"
					"<boxWidth>60.00000</boxWidth><boxLength>40.00000</boxLength><boxHeight>20.00000</boxHeight>"
				"</triggerVolume><deathEvent>horde complete</deathEvent><challengeOverride>90</challengeOverride><waveOverride>2</waveOverride>"
				"</spawnTrigger></SharedComponentData>"
			"</entry>"
			"<entry>"
				"<markerName>TestDoor_design_blockin_horde_open.Noun-1</markerName><markerId>2206862516</markerId>"
				"<nounDef>TestDoor_design_blockin_horde_open.Noun</nounDef>"
				"<SharedComponentData>"
					"<eventListenerDef><listener>"
						"<entry><event>horde complete</event><callback>OpenDoor</callback></entry>"
						"<entry><event>horde triggered</event><callback>CloseDoor</callback></entry>"
					"</listener></eventListenerDef>"
					"<defaultGfxState><name>default opened</name><animationStartTime>0.00000</animationStartTime></defaultGfxState>"
				"</SharedComponentData>"
			"</entry>"
			"<entry>"
				"<markerName>HordeGateTeleporter.Noun-2</markerName><markerId>2142959329</markerId>"
				"<nounDef>HordeGateTeleporter.Noun</nounDef>"
				"<SharedComponentData>"
					"<teleporter><destinationMarkerId>805925445</destinationMarkerId><triggerVolume>"
						"<onEnter>HordeGateTeleporter_OnEnter</onEnter><shape>1</shape><triggerActivationType>0</triggerActivationType>"
						"<boxWidth>15.00000</boxWidth><boxLength>1.00000</boxLength><boxHeight>1.00000</boxHeight>"
					"</triggerVolume><deferTriggerCreation>true</deferTriggerCreation></teleporter>"
					"<eventListenerDef><listener>"
						"<entry><event>horde triggered</event><callback>ActivateHordeGateTeleporter</callback></entry>"
						"<entry><event>horde complete</event><callback>DeactivateHordeGateTeleporter</callback></entry>"
					"</listener></eventListenerDef>"
				"</SharedComponentData>"
			"</entry>"
		"</markers></markerset>";
}

TEST_CASE("a horde trigger marker reads its spawnTrigger: volume, death event and overrides") {
	pugi::xml_document document;
	Game::Markerset markerset;
	markerset.Read(LoadNode(document, hordeMarkers, "markerset"));
	const auto& markers = markerset.GetMarkers();
	REQUIRE(markers.size() == 4);

	const auto& sphere = markers[0]->GetSpawnTrigger();
	REQUIRE(sphere);
	const auto& volume = sphere->GetTriggerVolume();
	CHECK(volume.GetShape() == Game::TriggerVolumeShape::Sphere);
	CHECK(volume.GetSphereRadius() == 15.f);
	CHECK(volume.GetActivationType() == Game::TriggerVolumeActivationType::FirstPlayerIn);
	CHECK(volume.IsTriggerOnceOnly());
	CHECK_FALSE(volume.IsServerOnly());
	CHECK(volume.GetTimeToActivate() == 0.f);
	CHECK(volume.GetOnEnter() == "HordeTrigger_OnEnterPlayer");
	CHECK(volume.GetEvents().GetOnEnter() == "horde triggered");
	CHECK(sphere->GetDeathEvent() == "horde complete");
	CHECK(sphere->GetChallengeOverride() == 0);
	CHECK(sphere->GetWaveOverride() == 0);

	const auto& box = markers[1]->GetSpawnTrigger();
	REQUIRE(box);
	CHECK(box->GetTriggerVolume().GetShape() == Game::TriggerVolumeShape::Box);
	CHECK(box->GetTriggerVolume().GetActivationType() == Game::TriggerVolumeActivationType::AllPlayers);
	CHECK(box->GetTriggerVolume().GetBoxWidth() == 60.f);
	CHECK(box->GetTriggerVolume().GetBoxLength() == 40.f);
	CHECK(box->GetTriggerVolume().GetBoxHeight() == 20.f);
	CHECK(box->GetChallengeOverride() == 90);
	CHECK(box->GetWaveOverride() == 2);

	CHECK_FALSE(markers[2]->GetSpawnTrigger());
}

TEST_CASE("a horde door reads its listeners and default graphics state, a gate its box and destination") {
	pugi::xml_document document;
	Game::Markerset markerset;
	markerset.Read(LoadNode(document, hordeMarkers, "markerset"));
	const auto& door = *markerset.GetMarkers()[2];
	REQUIRE(door.GetEventListeners().size() == 2);
	CHECK(door.GetEventListeners()[0].event == "horde complete");
	CHECK(door.GetEventListeners()[0].callback == "OpenDoor");
	CHECK(door.GetEventListeners()[1].event == "horde triggered");
	CHECK(door.GetEventListeners()[1].callback == "CloseDoor");
	CHECK(door.GetDefaultGfxState() == "default opened");

	const auto& gate = *markerset.GetMarkers()[3];
	REQUIRE(gate.GetTeleporterData());
	CHECK(gate.GetTeleporterData()->GetDestinationId() == 805925445);
	CHECK(gate.GetTeleporterData()->DeferTriggerCreation());
	const auto& volume = gate.GetTeleporterData()->GetTriggerVolumeData();
	REQUIRE(volume);
	CHECK(volume->GetActivationType() == Game::TriggerVolumeActivationType::AnyObject);
	CHECK(volume->GetBoxWidth() == 15.f);
	CHECK(volume->GetOnEnter() == "HordeGateTeleporter_OnEnter");
	REQUIRE(gate.GetEventListeners().size() == 2);
	CHECK(gate.GetEventListeners()[0].callback == "ActivateHordeGateTeleporter");
	CHECK(gate.GetDefaultGfxState().empty());
}

// A plain trigger zone (SharedComponentData triggerComponent, +0x20), as 1-1's tutorial unlock zone is
// written: its volume reads as a spawnTrigger's does.
TEST_CASE("a triggerComponent marker reads its volume") {
	const std::string xml =
		"<entry>"
			"<markerName>TriggerZone.Noun-3</markerName>"
			"<markerId>1000</markerId>"
			"<nounDef>TriggerZone.Noun</nounDef>"
			"<SharedComponentData>"
				"<triggerComponent>"
					"<triggerVolume>"
						"<shape>0</shape>"
						"<timeToActivate>2.00000</timeToActivate>"
						"<triggerOnceOnly>true</triggerOnceOnly>"
						"<triggerIfNotBeaten>false</triggerIfNotBeaten>"
						"<triggerActivationType>2</triggerActivationType>"
						"<luaCallbackOnEnter>nTutorial_RandomUnlock.main</luaCallbackOnEnter>"
						"<sphereRadius>20.00000</sphereRadius>"
						"<serverOnly>false</serverOnly>"
					"</triggerVolume>"
				"</triggerComponent>"
			"</SharedComponentData>"
		"</entry>";

	pugi::xml_document document;
	REQUIRE(document.load_string(xml.c_str()));
	Game::Marker marker;
	marker.Read(document.child("entry"));

	const auto& zone = marker.GetTriggerComponent();
	REQUIRE(zone);
	CHECK(zone->GetShape() == Game::TriggerVolumeShape::Sphere);
	CHECK(zone->GetSphereRadius() == 20.f);
	CHECK(zone->GetTimeToActivate() == 2.f);
	CHECK(zone->IsTriggerOnceOnly());
	CHECK_FALSE(zone->TriggersIfNotBeaten());
	CHECK_FALSE(zone->IsServerOnly());
	CHECK(zone->GetActivationType() == Game::TriggerVolumeActivationType::FirstPlayerIn);
	CHECK(zone->GetLuaCallbackOnEnter() == "nTutorial_RandomUnlock.main");
	CHECK_FALSE(marker.GetSpawnTrigger());

	// A marker without one has none.
	CHECK_FALSE(ReadTeleporterMarker("SharedComponentData").GetTriggerComponent());
}

namespace {
	Game::Marker ReadRotatedMarker(float x, float y, float z) {
		const std::string xml = std::format(
			"<entry><markerName>prefab_health_obelisk.Noun-1</markerName><nounDef>prefab_health_obelisk.Noun</nounDef>"
			"<rotDegrees><x>{}</x><y>{}</y><z>{}</z></rotDegrees></entry>", x, y, z);
		pugi::xml_document document;
		REQUIRE(document.load_string(xml.c_str()));
		Game::Marker marker;
		marker.Read(document.child("entry"));
		return marker;
	}
}

TEST_CASE("a marker's rotation is in degrees, as the client's rotDegrees field is named") {
	const auto turned = ReadRotatedMarker(0.f, 0.f, 90.f).GetOrientation() * glm::vec3(0.f, 1.f, 0.f);
	CHECK(turned.x == doctest::Approx(-1.f).epsilon(0.0001));
	CHECK(turned.y == doctest::Approx(0.f).epsilon(0.0001));
	CHECK(turned.z == doctest::Approx(0.f).epsilon(0.0001));

	const auto still = ReadRotatedMarker(0.f, 0.f, 0.f).GetOrientation();
	CHECK(still.w == doctest::Approx(1.f));
	CHECK(still.z == doctest::Approx(0.f));
}
