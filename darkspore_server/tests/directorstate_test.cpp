#include <doctest/doctest.h>

#include "game/directorstate.h"
#include "game/directortuning.h"
#include "game/hashednames.h"

#include "utils/functions.h"

#include <pugixml.hpp>

#include <string>
#include <vector>

using Game::DirectorStateFields;
using Game::DirectorStateTracker;
using Game::EncodeDirectorState;
namespace Bits = Game::DirectorStateBits;

TEST_CASE("DirectorState with only mbBossComplete is its bit and one byte, as 0xa1d800 reads it") {
	DirectorStateFields fields;
	fields.bossComplete = true;
	CHECK(EncodeDirectorState(fields, Bits::BossComplete) == std::vector<uint8_t> { 0x08, 0x01 });
}

TEST_CASE("DirectorState for a running horde is bits 4 and 6, a bool and a little-endian int") {
	DirectorStateFields fields;
	fields.hordeSpawned = true;
	fields.activeHordeWaves = 1;
	CHECK(EncodeDirectorState(fields, Bits::HordeSpawned | Bits::ActiveHordeWaves) ==
		std::vector<uint8_t> { 0x50, 0x01, 0x01, 0x00, 0x00, 0x00 });
}

TEST_CASE("the whole DirectorState is 0x7F, five bools, the boss id and the wave count: 14 bytes") {
	DirectorStateFields fields;
	fields.bossSpawned = false;
	fields.bossHorde = true;
	fields.captainSpawned = true;
	fields.bossComplete = false;
	fields.hordeSpawned = true;
	fields.bossId = 0x01020304;
	fields.activeHordeWaves = 2;

	const auto bytes = EncodeDirectorState(fields, Bits::All);
	REQUIRE(bytes.size() == 14);
	CHECK(bytes == std::vector<uint8_t> { 0x7F, 0x00, 0x01, 0x01, 0x00, 0x01, 0x04, 0x03, 0x02, 0x01, 0x02, 0x00, 0x00, 0x00 });
}

TEST_CASE("an all-zero DirectorState still sends every field, as the level start always has") {
	const auto bytes = EncodeDirectorState(DirectorStateFields {}, Bits::All);
	REQUIRE(bytes.size() == 14);
	CHECK(bytes.front() == 0x7F);
	for (size_t i = 1; i < bytes.size(); ++i) {
		CHECK(bytes[i] == 0);
	}
}

TEST_CASE("an empty mask sends the mask alone, and bit 7 is not a field") {
	DirectorStateFields fields;
	fields.bossSpawned = true;
	CHECK(EncodeDirectorState(fields, 0) == std::vector<uint8_t> { 0x00 });
	CHECK(EncodeDirectorState(fields, 0x80 | Bits::BossSpawned) == std::vector<uint8_t> { 0x01, 0x01 });
}

TEST_CASE("the tracker names the fields that changed, once, and nothing when a value is set again") {
	DirectorStateTracker tracker;
	CHECK_FALSE(tracker.HasChanges());
	CHECK(tracker.TakeChanges() == 0);

	tracker.SetHordeSpawned(true);
	tracker.SetActiveHordeWaves(1);
	CHECK(tracker.HasChanges());
	CHECK(tracker.TakeChanges() == (Bits::HordeSpawned | Bits::ActiveHordeWaves));
	CHECK(tracker.TakeChanges() == 0);

	tracker.SetHordeSpawned(true);
	tracker.SetActiveHordeWaves(1);
	CHECK(tracker.TakeChanges() == 0);

	tracker.SetBossId(77);
	tracker.SetBossComplete(true);
	tracker.SetBossHorde(true);
	tracker.SetCaptainSpawned(true);
	tracker.SetBossSpawned(true);
	CHECK(tracker.TakeChanges() == (Bits::BossId | Bits::BossComplete | Bits::BossHorde | Bits::CaptainSpawned | Bits::BossSpawned));
	CHECK(tracker.Get().bossId == 77);
	CHECK(tracker.Get().bossComplete);
}

namespace {
	// The exported DirectorTuning: the first table with the given value, the second with waves,
	// both one level deeper as the export writes them.
	Game::DirectorTuning ReadTuning(const std::vector<int>& waves) {
		std::string xml = "<directortuning><HealthPercentIncrease>";
		for (size_t i = 0; i < waves.size(); ++i) {
			xml += "<entry><entry>5.00000</entry></entry>";
		}
		xml += "</HealthPercentIncrease><DamagePercentIncrease>";
		for (int value : waves) {
			xml += "<entry><entry>" + std::to_string(value) + "</entry></entry>";
		}
		xml += "</DamagePercentIncrease></directortuning>";

		pugi::xml_document document;
		REQUIRE(document.load_string(xml.c_str()));
		return Game::DirectorTuning::FromXml(document.child("directortuning"));
	}

	// HordeDifficultyWave as the game ships it: 4 for 1-4, 5 for 5-36, 6 for 37-60, 7 for 61-72.
	std::vector<int> ShippedWaves() {
		std::vector<int> waves;
		for (int difficulty = 1; difficulty <= 72; ++difficulty) {
			waves.push_back(difficulty <= 4 ? 4 : difficulty <= 36 ? 5 : difficulty <= 60 ? 6 : 7);
		}
		return waves;
	}
}

TEST_CASE("the export's second DirectorTuning table is HordeDifficultyWave") {
	const auto tuning = ReadTuning(ShippedWaves());
	CHECK(tuning.GetHordeWaves(1) == 4);
	CHECK(tuning.GetHordeWaves(4) == 4);
	CHECK(tuning.GetHordeWaves(5) == 5);
	CHECK(tuning.GetHordeWaves(37) == 6);
	CHECK(tuning.GetHordeWaves(61) == 7);
	CHECK(tuning.GetOrbDifficultyScale(1) == doctest::Approx(5.f));
}

TEST_CASE("a difficulty outside DirectorTuning gives the nearest end, and an empty one nothing") {
	const auto tuning = ReadTuning(ShippedWaves());
	CHECK(tuning.GetHordeWaves(0) == 4);
	CHECK(tuning.GetHordeWaves(100) == 7);

	const Game::DirectorTuning empty;
	CHECK(empty.GetHordeWaves(1) == 0);
	CHECK(empty.GetOrbDifficultyScale(1) == 0.f);
}

TEST_CASE("a file filed under a hash gives that hash, any other none") {
	CHECK(Game::HashOfFileStem("0xFC016279.Noun") == 0xFC016279u);
	CHECK(Game::HashOfFileStem("0xfc016279") == 0xFC016279u);
	CHECK_FALSE(Game::HashOfFileStem("ZelemSpecialHaster.Noun"));
	CHECK_FALSE(Game::HashOfFileStem("0xFC01627.Noun"));
	CHECK_FALSE(Game::HashOfFileStem("0xFC016279x.Noun"));
	CHECK_FALSE(Game::HashOfFileStem("0xFC01627G.Noun"));
}

TEST_CASE("a hash-named noun is known by its NPC class's name when that name gives the hash") {
	CHECK(utils::hash_id("ZelemSpecialHaster_Captain") == 0xFC016279u);
	CHECK(Game::HashedNounName("0xFC016279.Noun", "ZelemSpecialHaster_Captain.NonPlayerClass") == std::string("ZelemSpecialHaster_Captain.Noun"));
	CHECK(utils::hash_id("ZelemSpecialHaster_Captain.Noun") == 0xd86fdcddu);

	// A pet names another class (0x603C1735.Noun uses NomadLightningPet): its name is not found.
	CHECK_FALSE(Game::HashedNounName("0x603C1735.Noun", "NomadLightningPet.NonPlayerClass"));
	CHECK_FALSE(Game::HashedNounName("0xFC016279.Noun", ""));
	CHECK_FALSE(Game::HashedNounName("ZelemSpecialHaster.Noun", "ZelemSpecialHaster.NonPlayerClass"));
	CHECK(Game::NameWithoutType("Zelem.LevelConfig") == "Zelem");
	CHECK(Game::NameWithoutType("Zelem") == "Zelem");
}
