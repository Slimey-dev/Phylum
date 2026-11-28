// Include
#include "game/objectivepackets.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

using namespace Game;

namespace {
	// FinishLevelQuickly's id, hash("FinishLevelQuickly").
	constexpr uint32_t finishLevelQuickly = 0xff9733ee;

	uint32_t U32At(const std::vector<uint8_t>& bytes, size_t offset) {
		return bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16) | (static_cast<uint32_t>(bytes[offset + 3]) << 24);
	}

	ObjectiveRecord Obelisks() {
		ObjectiveRecord record;
		record.id = 0x61c07561;
		record.state = { 4, 3, 2, 1 };
		for (int32_t player = 0; player < 4; ++player) {
			record.data[player] = { player * 10, player * 10 + 1, -1 };
		}
		return record;
	}
}

TEST_CASE("an objective record is the client's 56 bytes: id, four states, then data player by player") {
	std::vector<uint8_t> bytes;
	ObjectivePackets::AppendRecord(bytes, Obelisks());

	REQUIRE(bytes.size() == ObjectiveRecord::wireSize);
	CHECK(bytes.size() == 56);
	CHECK(U32At(bytes, 0) == 0x61c07561);
	CHECK(bytes[4] == 4);
	CHECK(bytes[5] == 3);
	CHECK(bytes[6] == 2);
	CHECK(bytes[7] == 1);
	// data[player][slot] at 8 + 12 * player + 4 * slot, little-endian.
	CHECK(U32At(bytes, 8) == 0);
	CHECK(U32At(bytes, 12) == 1);
	CHECK(U32At(bytes, 16) == 0xFFFFFFFF);
	CHECK(U32At(bytes, 8 + 12 * 3) == 30);
	CHECK(U32At(bytes, 8 + 12 * 3 + 4) == 31);
}

TEST_CASE("ObjectivesInitForLevel is a count and then every record") {
	ObjectiveRecord clock;
	clock.id = finishLevelQuickly;
	const auto bytes = ObjectivePackets::InitForLevel({ clock, Obelisks() });

	REQUIRE(bytes.size() == 1 + 2 * 56);
	CHECK(bytes[0] == 2);
	CHECK(U32At(bytes, 1) == finishLevelQuickly);
	CHECK(U32At(bytes, 1 + 56) == 0x61c07561);
	CHECK(bytes[1 + 56 + 4] == 4);

	CHECK(ObjectivePackets::InitForLevel({}) == std::vector<uint8_t> { 0 });
}

TEST_CASE("ObjectiveAdd is one record") {
	CHECK(ObjectivePackets::Add(Obelisks()).size() == 56);
}

TEST_CASE("ObjectiveUpdated is 23 bytes in the client's order") {
	ObjectiveUpdate update;
	update.id = 0x61c07561;
	update.player = ObjectivePackets::allPlayers;
	update.state = 0;
	update.voiceover = 0xA1B2C3D4;
	update.show = true;
	update.data = { 2, 3, 1 };

	const auto bytes = ObjectivePackets::Updated(update);
	REQUIRE(bytes.size() == ObjectivePackets::updateSize);
	CHECK(bytes.size() == 23);
	CHECK(U32At(bytes, 0) == 0x61c07561);
	CHECK(bytes[4] == 0xFF);
	CHECK(bytes[5] == 0);
	CHECK(U32At(bytes, 6) == 0xA1B2C3D4);
	CHECK(bytes[10] == 1);
	CHECK(U32At(bytes, 11) == 2);
	CHECK(U32At(bytes, 15) == 3);
	CHECK(U32At(bytes, 19) == 1);
}

TEST_CASE("an update for a player the client would write out of bounds with is not built") {
	ObjectiveUpdate update;
	update.id = finishLevelQuickly;

	for (const uint8_t player : { 0, 1, 2, 3 }) {
		update.player = player;
		CHECK(ObjectivePackets::Updated(update).size() == 23);
	}
	// The client has no bounds check: 4 to 254 write past the record (0x536da0).
	for (const uint8_t player : { 4, 5, 100, 254 }) {
		update.player = player;
		CHECK(ObjectivePackets::Updated(update).empty());
	}
}

TEST_CASE("ObjectivesComplete is the records and then sixteen result bytes") {
	ObjectiveRecord clock;
	clock.id = finishLevelQuickly;
	clock.state = { 4, 4, 4, 4 };
	const auto bytes = ObjectivePackets::Complete({ clock, Obelisks() });

	REQUIRE(bytes.size() == 1 + 2 * 56 + 16);
	CHECK(bytes[0] == 2);
	CHECK(U32At(bytes, 1) == finishLevelQuickly);
	CHECK(bytes[1 + 4] == 4);
	for (size_t i = 1 + 2 * 56; i < bytes.size(); ++i) {
		CHECK(bytes[i] == 0);
	}

	CHECK(ObjectivePackets::Complete({}).size() == 1 + 16);
}

// The vote's end-of-level panel shows bytes 1-3 of each player's four as that player's medal columns
// (0x536ee0 stores them, 0x43ed00 reads them). INFERRED order: gold, silver, bronze.
TEST_CASE("ObjectivesComplete's result bytes are each player's 0, gold, silver and bronze") {
	MedalCounts medals;
	medals.gold = { 1, 4, 0, 300 };
	medals.silver = { 2, 5, 0, 0 };
	medals.bronze = { 3, 6, 0, 0 };
	const auto bytes = ObjectivePackets::Complete({ Obelisks() }, medals);

	REQUIRE(bytes.size() == 1 + 56 + 16);
	const std::vector<uint8_t> results(bytes.end() - 16, bytes.end());
	// Player-major, as the reader takes four bytes a player.
	CHECK(results == std::vector<uint8_t> { 0, 1, 2, 3, 0, 4, 5, 6, 0, 0, 0, 0, 0, 255, 0, 0 });
}

TEST_CASE("each player's medals are counted from the records, a group objective's from player 0") {
	ObjectiveRecord group;
	group.id = finishLevelQuickly;
	group.state = { 4, 0, 0, 0 };
	// Obelisks: gold, silver, bronze and failed for players 0-3.
	const auto medals = MedalCounts::Count({ Obelisks(), group }, [](uint32_t id) { return id == finishLevelQuickly; });

	CHECK(medals.gold == std::array<uint32_t, 4> { 2, 1, 1, 1 });
	CHECK(medals.silver == std::array<uint32_t, 4> { 0, 1, 0, 0 });
	CHECK(medals.bronze == std::array<uint32_t, 4> { 0, 0, 1, 0 });

	const auto plain = MedalCounts::Count({ Obelisks(), group }, nullptr);
	CHECK(plain.gold == std::array<uint32_t, 4> { 2, 0, 0, 0 });
}
