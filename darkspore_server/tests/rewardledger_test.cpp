
// Include
#include "game/rewardledger.h"

#include <doctest/doctest.h>

using namespace Game;

namespace {
	LootMedals Medals(uint32_t gold, uint32_t silver, uint32_t bronze, uint32_t none = 0) {
		LootMedals medals;
		medals.gold = gold;
		medals.silver = silver;
		medals.bronze = bronze;
		medals.none = none;
		return medals;
	}

	std::vector<LootItem> Items(size_t count, uint32_t firstRigblock) {
		std::vector<LootItem> items(count);
		for (size_t i = 0; i < count; ++i) {
			items[i].rigblock = firstRigblock + static_cast<uint32_t>(i);
			items[i].rarity = LootRarity::special;
		}
		return items;
	}
}

TEST_CASE("medals add up over the chain's levels") {
	RewardLedger ledger;
	ledger.AddMedals(0, Medals(2, 1, 2, 1));
	ledger.AddMedals(0, Medals(2, 1, 2));
	CHECK(ledger.Medals(0).gold == 4);
	CHECK(ledger.Medals(0).silver == 2);
	CHECK(ledger.Medals(0).bronze == 4);
	CHECK(ledger.Medals(0).none == 1);
	CHECK(ledger.LevelsCompleted(0) == 2);
	CHECK(ledger.Medals(1).gold == 0);
	CHECK(ledger.Medals(9).gold == 0);
}

TEST_CASE("a 3-level chain stages 3 cash-out items, not 6") {
	RewardLedger ledger;
	for (size_t level = 1; level <= 3; ++level) {
		ledger.StageCashOut(0, Items(level, 100 * static_cast<uint32_t>(level)));
	}
	CHECK(ledger.CashOutItems(0).size() == 3);
	CHECK(ledger.CashOutItems(0).front().rigblock == 300);
	const auto handOver = ledger.TakeHandOver(0);
	CHECK(handOver.items.size() == 3);
}

TEST_CASE("a second hand-over in a chain gives nothing") {
	RewardLedger ledger;
	ledger.AddMedals(0, Medals(1, 0, 0));
	ledger.StageCashOut(0, Items(1, 5));
	ledger.AddDna(0, 12);
	const auto first = ledger.TakeHandOver(0);
	CHECK(first.items.size() == 1);
	CHECK(first.dna == 12);
	CHECK(ledger.HandedOver(0));
	ledger.StageCashOut(0, Items(1, 6));
	const auto second = ledger.TakeHandOver(0);
	CHECK(second.Empty());
	// A new chain hands over again.
	ledger.Clear();
	ledger.StageCashOut(0, Items(1, 7));
	CHECK(ledger.TakeHandOver(0).items.size() == 1);
}

TEST_CASE("a lost chain clears the ledger with nothing handed over") {
	RewardLedger ledger;
	ledger.AddMedals(1, Medals(3, 0, 0));
	ledger.AddDna(1, 40);
	ledger.StageCashOut(1, Items(2, 5));
	ledger.Clear();
	CHECK(ledger.Medals(1).gold == 0);
	CHECK(ledger.Dna(1) == 0);
	CHECK(ledger.CashOutItems(1).empty());
	CHECK(ledger.TakeHandOver(1).Empty());
}

TEST_CASE("pickups come before the cash-out items and take in-level ids from 1") {
	RewardLedger ledger;
	LootItem picked;
	picked.rigblock = 42;
	CHECK(ledger.AddPickup(0, picked) == 1);
	picked.rigblock = 43;
	CHECK(ledger.AddPickup(0, picked) == 2);
	ledger.StageCashOut(0, Items(1, 5));
	const auto handOver = ledger.TakeHandOver(0);
	REQUIRE(handOver.items.size() == 3);
	CHECK(handOver.items[0].rigblock == 42);
	CHECK(handOver.items[1].rigblock == 43);
	CHECK(handOver.items[2].rigblock == 5);
}

TEST_CASE("the ledger keeps the highest chain index won, per player, until the hand-over or a new chain") {
	RewardLedger ledger;
	CHECK(ledger.HighestWon(0) == 0);
	ledger.RecordWon(0, 2);
	ledger.RecordWon(0, 1);
	ledger.RecordWon(1, 3);
	CHECK(ledger.HighestWon(0) == 2);
	CHECK(ledger.HighestWon(1) == 3);
	CHECK(ledger.HighestWon(9) == 0);
	const auto handOver = ledger.TakeHandOver(0);
	CHECK(handOver.highestWon == 2);
	// Not a reward: an otherwise empty hand-over is still Empty().
	CHECK(handOver.Empty());
	CHECK(ledger.HighestWon(0) == 0);
	CHECK(ledger.TakeHandOver(0).highestWon == 0);
	ledger.Clear();
	CHECK(ledger.HighestWon(1) == 0);
}
