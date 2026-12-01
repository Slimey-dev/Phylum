// Include
#include "game/cashout.h"
#include "game/lootcatalog.h"
#include "game/lootroll.h"
#include "game/xptable.h"

#include <doctest/doctest.h>

#include <cstring>
#include <format>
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
		block.rarifiedChance64.fill(50);
		block.purifiedChance74.fill(30);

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

// 0x407540: "Roll 1-(100-a) for a Special item", "(101-a)-(100-b) Rarified", "(101-b)-100 Purified",
// with a = 0x64 and b = 0x74; the client's unique roll (0x9cd990) gives rarities 4, 5 and 6.
TEST_CASE("cash-out rolls fall in the client's unique bands") {
	CHECK(CashOutRarityForRoll(1, 17, 0) == 4);
	CHECK(CashOutRarityForRoll(83, 17, 0) == 4);
	CHECK(CashOutRarityForRoll(84, 17, 0) == 5);
	CHECK(CashOutRarityForRoll(100, 17, 0) == 5);
	CHECK(CashOutRarityForRoll(50, 50, 30) == 4);
	CHECK(CashOutRarityForRoll(51, 50, 30) == 5);
	CHECK(CashOutRarityForRoll(70, 50, 30) == 5);
	CHECK(CashOutRarityForRoll(71, 50, 30) == 6);
	CHECK(CashOutRarityForRoll(100, 0, 0) == 4);
	CHECK(CashOutRarityForRoll(1, 100, 100) == 6);
	// The bands are the roll's own tails.
	for (uint32_t roll = 1; roll <= 100; ++roll) {
		CHECK(CashOutRarityForRoll(roll, 21, 3) == RarityForLootRoll(roll, true, 0, 21, 3));
	}
}

TEST_CASE("the placeholder cash-out keeps its old bands") {
	CHECK(PlaceholderRarityForRoll(1, 50, 30) == 1);
	CHECK(PlaceholderRarityForRoll(51, 50, 30) == 2);
	CHECK(PlaceholderRarityForRoll(71, 50, 30) == 3);
}

TEST_CASE("a rolled item's record names its records by asset hash, 0 for no affix") {
	LootItem item;
	item.rigblock = 2;
	item.suffix = 10218;
	item.prefix = 140;
	item.itemLevel = 16;
	item.rarity = LootRarity::rarified;
	item.roll = 90;
	const auto roll = CashOutRoll::FromLootItem(item);
	CHECK(roll.rigblock == 0x477AC0C2);
	CHECK(roll.suffix == 0x41DBC990);
	CHECK(roll.prefix == 0x2ACFDDBB);
	CHECK(roll.prefixSecondary == 0);
	CHECK(roll.level == 16);
	CHECK(roll.rarity == 5);
	CHECK(roll.roll == 90);

	CashOutBlock block;
	block.planetsCompleted = 1;
	block.goldMedals[0] = 2;
	block.silverMedals[0] = 1;
	block.bronzeMedals[0] = 2;
	block.rarifiedChance64[0] = 17;
	block.purifiedChance74[0] = 0;
	block.rolls[0][0] = roll;
	const auto bytes = block.Bytes();
	// The record's fields: rigblock, suffix, prefix, second prefix, level, rarity, roll.
	CHECK(Dword(bytes, 0x90) == 0x477AC0C2);
	CHECK(Dword(bytes, 0x94) == 0x41DBC990);
	CHECK(Dword(bytes, 0x98) == 0x2ACFDDBB);
	CHECK(Dword(bytes, 0x9c) == 0);
	CHECK(Dword(bytes, 0xa0) == 16);
	CHECK(Dword(bytes, 0xa4) == 5);
	CHECK(Dword(bytes, 0xa8) == 90);
	// The medal fields hold what they are given, the chances at 0x64 and 0x74.
	CHECK(Dword(bytes, 0x34) == 2);
	CHECK(Dword(bytes, 0x44) == 1);
	CHECK(Dword(bytes, 0x54) == 2);
	CHECK(Dword(bytes, 0x64) == 17);
	CHECK(Dword(bytes, 0x74) == 0);
	// One planet: one item, the other three records of player 0 are all 0.
	for (size_t i = 0x90 + 0x24; i < 0x90 + 0x90; ++i) {
		CHECK(bytes[i] == 0);
	}
	const auto line = CashOutTrace(bytes, 0);
	CHECK(line.find("chances=17/0") != std::string::npos);
	CHECK(line.find(std::format("items={}:16:5:90,0:0:0:0", 0x477AC0C2u)) != std::string::npos);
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
		CHECK(Dword(bytes, record + 0x14) == PlaceholderRarityForRoll(roll, 50, 30));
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
	block.rarifiedChance64.fill(50);
	block.purifiedChance74.fill(30);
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
