
// Include
#include "rewardledger.h"

#include <algorithm>

// Game
namespace Game {
	namespace {
		const RewardLedger::Player& Empty() {
			static const RewardLedger::Player empty;
			return empty;
		}
	}

	void RewardLedger::AddMedals(size_t player, const LootMedals& medals) {
		if (player >= players) {
			return;
		}
		auto& entry = mPlayers[player].medals;
		entry.gold += medals.gold;
		entry.silver += medals.silver;
		entry.bronze += medals.bronze;
		entry.none += medals.none;
		++mPlayers[player].levelsCompleted;
	}

	void RewardLedger::RecordWon(size_t player, uint32_t index) {
		if (player < players) {
			mPlayers[player].highestWon = std::max(mPlayers[player].highestWon, index);
		}
	}

	uint32_t RewardLedger::HighestWon(size_t player) const {
		return player < players ? mPlayers[player].highestWon : 0;
	}

	const LootMedals& RewardLedger::Medals(size_t player) const {
		return player < players ? mPlayers[player].medals : Empty().medals;
	}

	uint32_t RewardLedger::LevelsCompleted(size_t player) const {
		return player < players ? mPlayers[player].levelsCompleted : 0;
	}

	void RewardLedger::StageCashOut(size_t player, std::vector<LootItem> items) {
		if (player < players) {
			mPlayers[player].cashOutItems = std::move(items);
		}
	}

	const std::vector<LootItem>& RewardLedger::CashOutItems(size_t player) const {
		return player < players ? mPlayers[player].cashOutItems : Empty().cashOutItems;
	}

	void RewardLedger::AddDna(size_t player, int64_t dna) {
		if (player < players && dna > 0) {
			mPlayers[player].dna += dna;
			mPlayers[player].levelDna += dna;
		}
	}

	int64_t RewardLedger::TakeLevelDna(size_t player) {
		if (player >= players) {
			return 0;
		}
		const auto dna = mPlayers[player].levelDna;
		mPlayers[player].levelDna = 0;
		return dna;
	}

	int64_t RewardLedger::Dna(size_t player) const {
		return player < players ? mPlayers[player].dna : 0;
	}

	void RewardLedger::SetXpGain(size_t player, uint32_t xpGain) {
		if (player < players) {
			mPlayers[player].xpGain = xpGain;
		}
	}

	uint32_t RewardLedger::XpGain(size_t player) const {
		return player < players ? mPlayers[player].xpGain : 0;
	}

	uint32_t RewardLedger::AddPickup(size_t player, const LootItem& item) {
		const uint32_t id = mNextPickupId++;
		if (mNextPickupId == 0) {
			mNextPickupId = 1;
		}
		if (player < players) {
			mPlayers[player].pickups.push_back(item);
		}
		return id;
	}

	const std::vector<LootItem>& RewardLedger::Pickups(size_t player) const {
		return player < players ? mPlayers[player].pickups : Empty().pickups;
	}

	RewardLedger::HandOver RewardLedger::TakeHandOver(size_t player) {
		HandOver handOver;
		if (player >= players || mHandedOver[player]) {
			return handOver;
		}
		auto& entry = mPlayers[player];
		handOver.dna = entry.dna;
		handOver.xpGain = entry.xpGain;
		handOver.items = entry.pickups;
		handOver.items.insert(handOver.items.end(), entry.cashOutItems.begin(), entry.cashOutItems.end());
		handOver.highestWon = entry.highestWon;
		entry = {};
		mHandedOver[player] = true;
		return handOver;
	}

	bool RewardLedger::HandedOver(size_t player) const {
		return player < players && mHandedOver[player];
	}

	void RewardLedger::Clear() {
		mPlayers = {};
		mHandedOver = {};
	}
}
