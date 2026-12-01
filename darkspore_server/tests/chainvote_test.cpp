// Include
#include "game/chainvote.h"

#include <doctest/doctest.h>

#include <cstring>

using namespace Game;

namespace {
	template<typename T>
	T At(const std::array<uint8_t, ChainVoteFields::size>& bytes, size_t offset) {
		T value {};
		std::memcpy(&value, bytes.data() + offset, sizeof(T));
		return value;
	}
}

TEST_CASE("WriteChainVote puts each field where the client reads it after a won level") {
	ChainVoteFields fields;
	fields.nextLevel = 0x11111111;
	fields.nextIndex = 2;
	fields.starLevel = 0;
	fields.seconds = 150.f;
	fields.won = 1;
	for (uint32_t i = 0; i < 6; ++i) {
		fields.enemyNouns[i] = 0xA0 + i;
	}
	fields.preload = { 0xB0, 0xB1 };
	fields.camera = 0xC0;
	fields.unreadCamera = 0xC1;
	fields.voiceOver = 0xD0;
	fields.chainCap = 5;
	fields.resultsIndex = 1;
	for (uint32_t i = 0; i < 4; ++i) {
		fields.dna[i] = 30 + 30 * i;
		fields.xp[i] = 40 + 40 * i;
		fields.rows[i].playerIndex = static_cast<uint8_t>(i);
		fields.rows[i].kills = 7 + i;
		fields.rows[i].damageDealt = 100.f + i;
		fields.rows[i].healingReceived = 9.f;
	}
	fields.cameraOverride = 0xE0;
	fields.finishedLevel = 0x22222222;

	const auto bytes = WriteChainVote(fields);
	CHECK(bytes.size() == 0x151);
	CHECK(At<uint32_t>(bytes, 0x00) == 0x11111111);
	CHECK(At<uint32_t>(bytes, 0x04) == 2);
	CHECK(At<uint32_t>(bytes, 0x08) == 0);
	CHECK(At<float>(bytes, 0x0C) == 150.f);
	CHECK(At<uint8_t>(bytes, 0x10) == 1);
	for (uint32_t i = 0; i < 6; ++i) {
		CHECK(At<uint32_t>(bytes, 0x11 + 4 * i) == 0xA0 + i);
	}
	CHECK(At<uint32_t>(bytes, 0x29) == 0xB0);
	CHECK(At<uint32_t>(bytes, 0x2D) == 0xB1);
	// 0x31..0x38: not read, written as zeros.
	for (size_t i = 0x31; i < 0x39; ++i) {
		CHECK(bytes[i] == 0);
	}
	CHECK(At<uint32_t>(bytes, 0x39) == 0xC0);
	CHECK(At<uint32_t>(bytes, 0x3D) == 0xC1);
	CHECK(At<uint32_t>(bytes, 0x41) == 0xC1);
	CHECK(At<uint32_t>(bytes, 0x45) == 0xD0);
	CHECK(At<uint32_t>(bytes, 0x49) == 5);
	CHECK(At<uint32_t>(bytes, 0x4D) == 0);
	CHECK(At<uint32_t>(bytes, 0x51) == 1);
	CHECK(At<uint32_t>(bytes, 0x55) == 30);
	CHECK(At<uint32_t>(bytes, 0x61) == 120);
	CHECK(At<uint32_t>(bytes, 0x65) == 40);
	for (uint32_t p = 0; p < 4; ++p) {
		// The row's index first, its kills next (0x43e9a0's loop at 0x43ec90).
		CHECK(At<uint8_t>(bytes, 0x75 + 0x19 * p) == p);
		CHECK(At<uint32_t>(bytes, 0x76 + 0x19 * p) == 7 + p);
		CHECK(At<float>(bytes, 0x7E + 0x19 * p) == 100.f + p);
		CHECK(At<float>(bytes, 0x8A + 0x19 * p) == 9.f);
	}
	CHECK(At<uint32_t>(bytes, 0xD9) == 0xE0);
	CHECK(At<uint32_t>(bytes, 0xE9) == 0x22222222);
	for (size_t i = 0xED; i < bytes.size(); ++i) {
		CHECK(bytes[i] == 0);
	}
}

TEST_CASE("WriteChainVote leaves the results block empty before a run") {
	ChainVoteFields fields;
	fields.won = 0;
	fields.resultsIndex = 9;
	fields.dna = { 1, 2, 3, 4 };
	fields.rows[0].kills = 99;
	fields.finishedLevel = 0x33;
	const auto bytes = WriteChainVote(fields);
	for (size_t i = 0x4D; i < 0xD9; ++i) {
		CHECK(bytes[i] == 0);
	}
	CHECK(At<uint32_t>(bytes, 0xE9) == 0x33);
}

TEST_CASE("The client's cap rule forces Cash Out unless cap > won or cap is 5") {
	for (uint8_t won = 1; won <= 7; ++won) {
		CHECK_FALSE(ClientForcesCashOut(5, won));
	}
	CHECK(ClientForcesCashOut(0, 1));
	CHECK(ClientForcesCashOut(1, 1));
	CHECK_FALSE(ClientForcesCashOut(3, 2));
	CHECK(ClientForcesCashOut(3, 3));
}
