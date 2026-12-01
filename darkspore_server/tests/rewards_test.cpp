
// Include
#include "game/lootroll.h"
#include "game/rewardledger.h"
#include "game/xptable.h"
#include "sporenet/rewards.h"

#include <doctest/doctest.h>

#include <limits>

using namespace SporeNet;

namespace {
	Game::LootItem Item(uint32_t rigblock, uint32_t rarity = Game::LootRarity::special) {
		Game::LootItem item;
		item.rigblock = rigblock;
		item.suffix = 10218;
		item.itemLevel = 11;
		item.rarity = rarity;
		return item;
	}

	RewardGrant Grant(int64_t dna, uint32_t xp, std::vector<uint32_t> rigblocks) {
		RewardGrant grant;
		grant.dna = dna;
		grant.xpGain = xp;
		for (const auto rigblock : rigblocks) {
			grant.parts.push_back(Part::FromLoot(Item(rigblock), 0, 30));
		}
		return grant;
	}

	// What Instance::HandOverRewards does with a ledger's hand-over (SAVE_PROGRESSION on or off).
	RewardGrant FromHandOver(const Game::RewardLedger::HandOver& handOver, bool progressionOn = false) {
		RewardGrant grant;
		grant.dna = handOver.dna;
		grant.xpGain = handOver.xpGain;
		for (const auto& item : handOver.items) {
			grant.parts.push_back(Part::FromLoot(item, 0, 30));
		}
		grant.chainProgression = progressionOn ? handOver.highestWon : 0;
		return grant;
	}

	RewardGrant ProgressionOnly(uint32_t index) {
		RewardGrant grant;
		grant.chainProgression = index;
		return grant;
	}
}

TEST_CASE("a commit adds the DNA, the XP and the parts, the parts at the end in order") {
	Account account;
	account.level = 1;
	account.xp = 0;
	account.dna = 100;
	Parts parts;
	parts.AddPart(Part(5));
	REQUIRE(RewardCommit::Apply(account, parts, Grant(12, 3000, { 2, 3 })));
	CHECK(account.dna == 112);
	CHECK(account.xp == 3000);
	CHECK(account.level == 3);
	REQUIRE(parts.size() == 3);
	// API ids are the 1-based positions: 2 and 3.
	CHECK(parts.GetPart(1).GetRigblockId() == 2);
	CHECK(parts.GetPart(2).GetRigblockId() == 3);
	CHECK(parts.GetPart(2).GetRarity() == StoredPartRarity::Special);
}

TEST_CASE("DNA saturates and XP stops at the cap") {
	Account account;
	account.dna = std::numeric_limits<uint32_t>::max() - 5;
	account.level = 100;
	account.xp = Game::XpTable::maxClientXp;
	Parts parts;
	RewardCommit::Apply(account, parts, Grant(12, 3000, {}));
	CHECK(account.dna == std::numeric_limits<uint32_t>::max());
	CHECK(account.xp == Game::XpTable::maxClientXp);
	CHECK(account.level == 100);
	// At the cap with nothing else, nothing changes.
	CHECK_FALSE(RewardCommit::Apply(account, parts, Grant(0, 3000, {})));
}

TEST_CASE("a second commit adds nothing") {
	RewardMailbox mailbox;
	Account account;
	Parts parts;
	mailbox.Post(Grant(10, 0, { 2 }));
	CHECK(mailbox.Pending() == 1);
	CHECK(mailbox.Commit(account, parts) == 1);
	CHECK(mailbox.Commit(account, parts) == 0);
	CHECK(account.dna == 10);
	CHECK(parts.size() == 1);
	// An empty grant is not even posted.
	mailbox.Post(RewardGrant {});
	CHECK(mailbox.Pending() == 0);
}

TEST_CASE("kill DNA staged in the ledger reaches the account once") {
	Game::RewardLedger ledger;
	ledger.AddDna(0, 3);
	ledger.AddDna(0, 4);
	ledger.StageCashOut(0, { Item(2) });
	RewardMailbox mailbox;
	mailbox.Post(FromHandOver(ledger.TakeHandOver(0)));
	// A second Cash Out message of the same chain posts nothing.
	mailbox.Post(FromHandOver(ledger.TakeHandOver(0)));
	Account account;
	account.dna = 1000;
	Parts parts;
	mailbox.Commit(account, parts);
	mailbox.Commit(account, parts);
	CHECK(account.dna == 1007);
	CHECK(parts.size() == 1);
}

TEST_CASE("a lost chain posts nothing") {
	Game::RewardLedger ledger;
	ledger.AddDna(0, 9);
	ledger.StageCashOut(0, { Item(2) });
	ledger.Clear(); // FailLevel
	const auto handOver = ledger.TakeHandOver(0);
	CHECK(handOver.Empty());
	RewardMailbox mailbox;
	mailbox.Post(FromHandOver(handOver));
	CHECK(mailbox.Pending() == 0);
}

TEST_CASE("pickups and the cash-out reach the account in one grant, pickups first") {
	Game::RewardLedger ledger;
	ledger.AddPickup(0, Item(40, Game::LootRarity::common));
	ledger.AddPickup(0, Item(41, Game::LootRarity::uncommon));
	ledger.StageCashOut(0, { Item(2) });
	RewardMailbox mailbox;
	mailbox.Post(FromHandOver(ledger.TakeHandOver(0)));
	CHECK(mailbox.Pending() == 1);
	Account account;
	Parts parts;
	mailbox.Commit(account, parts);
	REQUIRE(parts.size() == 3);
	CHECK(parts.GetPart(0).GetRigblockId() == 40);
	CHECK(parts.GetPart(0).GetRarity() == StoredPartRarity::Common);
	CHECK(parts.GetPart(1).GetRigblockId() == 41);
	CHECK(parts.GetPart(2).GetRigblockId() == 2);
}

TEST_CASE("a part added another way before the commit does not break the positions") {
	RewardMailbox mailbox;
	mailbox.Post(Grant(0, 0, { 2 }));
	Account account;
	Parts parts;
	parts.AddPart(Part(7)); // say, a vendor purchase
	mailbox.Commit(account, parts);
	REQUIRE(parts.size() == 2);
	CHECK(parts.GetPart(0).GetRigblockId() == 7);
	CHECK(parts.GetPart(1).GetRigblockId() == 2);
}

TEST_CASE("the next panel starts from the XP not yet committed") {
	RewardMailbox mailbox;
	Account account;
	account.level = 1;
	account.xp = 0;
	mailbox.Post(Grant(0, 3000, {}));
	const auto [level, xp] = mailbox.ViewLevelAndXp(account);
	CHECK(level == 3);
	CHECK(xp == 3000);
	CHECK(account.xp == 0);
}

TEST_CASE("a joining player's view is the committed account, not the pending grants") {
	RewardMailbox mailbox;
	Account account;
	account.level = 4;
	account.xp = 5000;
	account.dna = 70;
	account.chainProgression = 0;
	Parts parts;
	auto grant = Grant(30, 3000, { 2 });
	grant.chainProgression = 1;
	mailbox.Post(grant);
	auto view = mailbox.View(account);
	CHECK(view.level == 4);
	CHECK(view.xp == 5000);
	CHECK(view.dna == 70);
	CHECK(view.chainProgression == 0);

	REQUIRE(mailbox.Commit(account, parts) == 1);
	view = mailbox.View(account);
	CHECK(view.level == account.level);
	CHECK(view.xp == account.xp);
	CHECK(view.dna == 100);
	CHECK(view.chainProgression == 1);
}

TEST_CASE("a commit raises chain_progression to the run's highest won index, never lowers it, at most 72") {
	Account account;
	account.chainProgression = 0;
	Parts parts;
	auto grant = Grant(12, 0, { 2 });
	grant.chainProgression = 1;
	REQUIRE(RewardCommit::Apply(account, parts, grant));
	CHECK(account.chainProgression == 1);
	CHECK(account.dna == 12);

	// A replay of 1-1 changes nothing; a lower index never lowers it.
	CHECK_FALSE(RewardCommit::Apply(account, parts, ProgressionOnly(1)));
	CHECK(account.chainProgression == 1);
	account.chainProgression = 5;
	CHECK_FALSE(RewardCommit::Apply(account, parts, ProgressionOnly(2)));
	CHECK(account.chainProgression == 5);

	// Capped at the MapRoom's top; an account already past it (by hand) keeps its value.
	CHECK(RewardCommit::Apply(account, parts, ProgressionOnly(200)));
	CHECK(account.chainProgression == RewardCommit::maxChainProgression);
	CHECK(account.chainProgression == 72);
	account.chainProgression = 80;
	CHECK_FALSE(RewardCommit::Apply(account, parts, ProgressionOnly(75)));
	CHECK(account.chainProgression == 80);
}

TEST_CASE("a grant with only the progression is posted and raises it") {
	RewardMailbox mailbox;
	Account account;
	account.dna = 100;
	Parts parts;
	const auto grant = ProgressionOnly(2);
	CHECK_FALSE(grant.Empty());
	mailbox.Post(grant);
	CHECK(mailbox.Pending() == 1);
	CHECK(mailbox.Commit(account, parts) == 1);
	CHECK(account.chainProgression == 2);
	CHECK(account.dna == 100);
	CHECK(parts.size() == 0);
	// The XP view is not touched by it.
	CHECK(mailbox.ViewLevelAndXp(account) == std::pair<uint32_t, uint32_t> { account.level, account.xp });
}

TEST_CASE("an empty chain's hand-over still carries the level it won") {
	// A 1-1 win with no DNA, no XP (an account at the cap) and no part: the hand-over is empty as a reward,
	// the progression goes all the same.
	Game::RewardLedger ledger;
	ledger.RecordWon(0, 1);
	const auto handOver = ledger.TakeHandOver(0);
	CHECK(handOver.Empty());
	CHECK(handOver.highestWon == 1);
	RewardMailbox mailbox;
	mailbox.Post(FromHandOver(handOver, true));
	CHECK(mailbox.Pending() == 1);
	Account account;
	Parts parts;
	CHECK(mailbox.Commit(account, parts) == 1);
	CHECK(account.chainProgression == 1);
}

TEST_CASE("with SAVE_PROGRESSION off a hand-over changes no progression") {
	Game::RewardLedger ledger;
	ledger.RecordWon(0, 1);
	ledger.AddDna(0, 7);
	RewardMailbox mailbox;
	mailbox.Post(FromHandOver(ledger.TakeHandOver(0), false));
	Account account;
	Parts parts;
	CHECK(mailbox.Commit(account, parts) == 1);
	CHECK(account.dna == 7);
	CHECK(account.chainProgression == 0);

	// An otherwise empty hand-over posts nothing, as before.
	Game::RewardLedger empty;
	empty.RecordWon(0, 1);
	mailbox.Post(FromHandOver(empty.TakeHandOver(0), false));
	CHECK(mailbox.Pending() == 0);
	CHECK(account.chainProgression == 0);
}

TEST_CASE("a chain that wins 1-1 and 1-2 records 2 in one grant") {
	Game::RewardLedger ledger;
	ledger.RecordWon(0, 1);
	ledger.StageCashOut(0, { Item(2) });
	ledger.RecordWon(0, 2);
	ledger.StageCashOut(0, { Item(2), Item(3) });
	RewardMailbox mailbox;
	mailbox.Post(FromHandOver(ledger.TakeHandOver(0), true));
	Account account;
	account.chainProgression = 1;
	Parts parts;
	CHECK(mailbox.Commit(account, parts) == 1);
	CHECK(account.chainProgression == 2);
	CHECK(parts.size() == 2);
}

TEST_CASE("a lost run keeps the levels it won: the progression goes, the rewards do not") {
	// FailLevel (Instance::KeepProgressionOfLostRun): the ledger's highest won index, then Clear().
	Game::RewardLedger ledger;
	ledger.RecordWon(0, 1);
	ledger.AddDna(0, 9);
	ledger.StageCashOut(0, { Item(2) });
	RewardMailbox mailbox;
	mailbox.Post(ProgressionOnly(ledger.HighestWon(0)));
	ledger.Clear();
	CHECK(ledger.HighestWon(0) == 0);
	CHECK(ledger.TakeHandOver(0).Empty());
	Account account;
	account.dna = 50;
	Parts parts;
	CHECK(mailbox.Commit(account, parts) == 1);
	CHECK(account.chainProgression == 1);
	CHECK(account.dna == 50);
	CHECK(parts.size() == 0);
}
