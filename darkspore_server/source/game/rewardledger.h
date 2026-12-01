
#ifndef _GAME_REWARDLEDGER_HEADER
#define _GAME_REWARDLEDGER_HEADER

// Include
#include "lootroll.h"
#include "lootrules.h"

#include <array>
#include <cstdint>
#include <vector>

// Game
namespace Game {
	// RewardLedger
	// What each player of an instance has earned in the current chain, until it is handed over at the
	// Cash Out (docs/loot.md). No account access: the hand-over gives a copy, which the caller posts.
	// Its life:
	// - accumulates over the chain: the medal totals, the DNA collected, the picked-up items;
	// - replaced at each CompleteLevel: the staged cash-out items and XP before/after;
	// - cleared on the hand-over (once per chain; a second hand-over gives nothing), and cleared with
	//   nothing handed over when the chain is lost or the instance goes.
	class RewardLedger {
		public:
			static constexpr size_t players = 4;

			struct Player {
				LootMedals medals;
				int64_t dna = 0;
				int64_t levelDna = 0; // since the last CompleteLevel (the vote panel's DNA collected)
				std::vector<LootItem> cashOutItems;
				std::vector<LootItem> pickups;
				uint32_t xpGain = 0;
				uint32_t levelsCompleted = 0;
				uint32_t highestWon = 0; // the highest chain index won in this chain (RecordWon)
			};

			// What one hand-over gives.
			struct HandOver {
				int64_t dna = 0;
				uint32_t xpGain = 0;
				std::vector<LootItem> items; // the pickups first, then the cash-out items
				uint32_t highestWon = 0; // for SAVE_PROGRESSION; not a reward, so Empty() leaves it out
				bool Empty() const { return dna == 0 && xpGain == 0 && items.empty(); }
			};

			void AddMedals(size_t player, const LootMedals& medals);
			// A level of this chain index won (CompleteLevel): the highest one is what the account's
			// chain_progression is raised to (SAVE_PROGRESSION, docs/loot.md). Cleared with the rest.
			void RecordWon(size_t player, uint32_t index);
			uint32_t HighestWon(size_t player) const;
			const LootMedals& Medals(size_t player) const;
			uint32_t LevelsCompleted(size_t player) const;

			// Replaces the player's staged cash-out items (CompleteLevel rolls them for the chain so far).
			void StageCashOut(size_t player, std::vector<LootItem> items);
			const std::vector<LootItem>& CashOutItems(size_t player) const;

			void AddDna(size_t player, int64_t dna);
			int64_t Dna(size_t player) const;
			// The DNA collected since the last call (CompleteLevel takes it for the vote panel).
			int64_t TakeLevelDna(size_t player);

			void SetXpGain(size_t player, uint32_t xpGain);
			uint32_t XpGain(size_t player) const;

			// An item picked up in the level; its in-level id (1, 2, ...: never 0) for LootPickup.
			uint32_t AddPickup(size_t player, const LootItem& item);
			const std::vector<LootItem>& Pickups(size_t player) const;

			// Takes everything the player earned in this chain and clears it. Once per chain: a second call
			// before Clear() gives an empty hand-over.
			HandOver TakeHandOver(size_t player);
			bool HandedOver(size_t player) const;

			// A new chain, or a lost one: everything goes, nothing is handed over.
			void Clear();

		private:
			std::array<Player, players> mPlayers {};
			std::array<bool, players> mHandedOver {};
			uint32_t mNextPickupId = 1;
	};
}

#endif
