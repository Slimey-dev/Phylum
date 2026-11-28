// Include
#include "game/cashout.h"
#include "game/xptable.h"

#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <random>

using namespace Game;

namespace {
	uint32_t Dword(const std::array<uint8_t, CashOutBlock::size>& bytes, size_t offset) {
		return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
			(static_cast<uint32_t>(bytes[offset + 2]) << 16) | (static_cast<uint32_t>(bytes[offset + 3]) << 24);
	}

	// What the cash-out panel (0x407540) does with player p's block: present when roll 0's rigblock is
	// nonzero (0x407ec9), then levels and fills from XP before and after (0x408128-0x4081cc).
	struct PanelPlayer {
		bool present = false;
		uint32_t startingLevel = 0;
		uint32_t level = 0;
		double startingPercent = 0;
		double percent = 0;
	};

	PanelPlayer ReadPanel(const std::array<uint8_t, CashOutBlock::size>& bytes, size_t p) {
		PanelPlayer panel;
		panel.present = Dword(bytes, 0x90 + 0x90 * p) != 0;
		if (panel.present) {
			const auto before = Dword(bytes, 0x14 + 4 * p);
			const auto after = Dword(bytes, 0x24 + 4 * p);
			panel.startingLevel = XpTable::LevelForXp(before);
			panel.level = XpTable::LevelForXp(after);
			panel.startingPercent = XpTable::PercentForXp(before);
			panel.percent = XpTable::PercentForXp(after);
		}
		return panel;
	}

	// The block CompleteLevel builds for one player on the play test's account (level 100, xp 10000).
	CashOutBlock OnePlayerBlock() {
		CashOutBlock block;
		block.planetsCompleted = 1;
		block.goldMedals = { 2, 0, 0, 0 };
		block.uniqueChances.fill(50);
		block.rareChances.fill(30);

		const auto xp = XpTable::ClientXp(XpTable::NormaliseXp(100, 10000));
		block.dna[0] = 50;
		block.xpBefore[0] = xp;
		block.xpAfter[0] = xp;
		std::mt19937 generator(7);
		const auto draw = [&generator](uint32_t low, uint32_t high) {
			return std::uniform_int_distribution<uint32_t>(low, high)(generator);
		};
		for (auto& roll : block.rolls[0]) {
			roll = MakeCashOutRoll(draw, XpTable::NormaliseLevel(100), 50, 30);
		}
		return block;
	}
}

TEST_CASE("loot rigblock hashes are the asset catalog's") {
	CHECK(LootRigblockHash(1) == 0x7ad183eb);
	CHECK(LootRigblockHash(2) == 0x477ac0c2);
}

TEST_CASE("cash-out rolls fall in the client's bands") {
	CHECK(RarityForRoll(1, 50, 30) == 1);
	CHECK(RarityForRoll(50, 50, 30) == 1);
	CHECK(RarityForRoll(51, 50, 30) == 2);
	CHECK(RarityForRoll(70, 50, 30) == 2);
	CHECK(RarityForRoll(71, 50, 30) == 3);
	CHECK(RarityForRoll(100, 50, 30) == 3);
	CHECK(RarityForRoll(100, 0, 0) == 1);
	CHECK(RarityForRoll(1, 100, 100) == 3);
}

TEST_CASE("the cash-out block has the client's layout and no unset bytes") {
	const auto block = OnePlayerBlock();
	const auto bytes = block.Bytes();
	REQUIRE(bytes.size() == 712);

	CHECK(Dword(bytes, 0x00) == 1);
	// DNA is an int per player ("%d"), not the float 50.0 (0x42480000 = "1112014848 DNA Collected").
	CHECK(Dword(bytes, 0x04) == 50);
	CHECK(Dword(bytes, 0x08) == 0);
	CHECK(Dword(bytes, 0x0c) == 0);
	CHECK(Dword(bytes, 0x10) == 0);
	CHECK(Dword(bytes, 0x14) == 2410500);
	CHECK(Dword(bytes, 0x24) == 2410500);
	CHECK(Dword(bytes, 0x34) == 2);
	CHECK(Dword(bytes, 0x64) == 50);
	CHECK(Dword(bytes, 0x74) == 30);
	for (size_t i = 0x84; i < 0x90; ++i) {
		CHECK(bytes[i] == 0);
	}

	// Player 0's four items: a nameable rigblock, the level, a roll in 1..100 and its band's rarity.
	for (size_t slot = 0; slot < 4; ++slot) {
		const size_t record = 0x90 + 0x24 * slot;
		const auto rigblock = Dword(bytes, record);
		bool known = false;
		for (uint32_t n = 2; n <= 1573 && !known; ++n) {
			known = rigblock == LootRigblockHash(n);
		}
		CHECK(known);
		CHECK(Dword(bytes, record + 0x04) == 0);
		CHECK(Dword(bytes, record + 0x08) == 0);
		CHECK(Dword(bytes, record + 0x0c) == 0);
		CHECK(Dword(bytes, record + 0x10) == 100);
		const auto roll = Dword(bytes, record + 0x18);
		CHECK(roll >= 1);
		CHECK(roll <= 100);
		CHECK(Dword(bytes, record + 0x14) == RarityForRoll(roll, 50, 30));
		if (slot < 3) {
			for (size_t i = record + 0x1c; i < record + 0x24; ++i) {
				CHECK(bytes[i] == 0);
			}
		}
	}
	// Players 1-3 are absent: every byte of their records is 0.
	for (size_t i = 0x90 + 0x90; i < bytes.size(); ++i) {
		CHECK(bytes[i] == 0);
	}

	// What the panel shows: player 0 there, the bar between sane values and not moving (no XP earned),
	// the others absent.
	const auto panel = ReadPanel(bytes, 0);
	CHECK(panel.present);
	CHECK(panel.startingLevel <= panel.level);
	CHECK(panel.level <= 99);
	CHECK(panel.startingPercent >= 0.0);
	CHECK(panel.startingPercent <= 100.0);
	CHECK(panel.percent >= 0.0);
	CHECK(panel.percent <= 100.0);
	for (size_t p = 1; p < 4; ++p) {
		CHECK_FALSE(ReadPanel(bytes, p).present);
	}
}

TEST_CASE("the last item record ends at the block's end") {
	CashOutBlock block;
	block.rolls[3][3].roll = 0x11223344;
	const auto bytes = block.Bytes();
	CHECK(Dword(bytes, 0x90 + 0x24 * 15 + 0x18) == 0x11223344);
	CHECK(0x90 + 0x24 * 15 + 0x1c == CashOutBlock::size);
}

TEST_CASE("the cash-out trace reads each player's DNA, XP and items back from the bytes") {
	CashOutBlock block;
	block.planetsCompleted = 2;
	block.dna[1] = 50;
	block.xpBefore[1] = 2410500;
	block.xpAfter[1] = 2410500;
	block.goldMedals[1] = 3;
	block.uniqueChances.fill(50);
	block.rareChances.fill(30);
	block.rolls[1][0] = { LootRigblockHash(2), 0, 0, 0, 100, 1, 7 };
	block.rolls[1][3] = { LootRigblockHash(1573), 0, 0, 0, 100, 3, 99 };
	const auto bytes = block.Bytes();

	const auto line = CashOutTrace(bytes, 1);
	CHECK(line.starts_with("CASHOUT player=1 planets=2 dna=50 xpBefore=2410500 xpAfter=2410500 medals=3/0/0 chances=50/30 bonus=0 items="));
	CHECK(line.find(std::to_string(LootRigblockHash(2)) + ":100:1:7,") != std::string::npos);
	CHECK(line.find("," + std::to_string(LootRigblockHash(1573)) + ":100:3:99 digest=") != std::string::npos);
	CHECK(CashOutTrace(bytes, 4) == "CASHOUT skip player=4");

	// The digest follows every byte.
	auto changed = bytes;
	changed[0x2c7] ^= 1;
	CHECK(CashOutDigest(changed) != CashOutDigest(bytes));
}
