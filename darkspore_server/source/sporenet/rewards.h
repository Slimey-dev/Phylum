
#ifndef _SPORENET_REWARDS_HEADER
#define _SPORENET_REWARDS_HEADER

// Include
#include "account.h"
#include "part.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// SporeNet
namespace SporeNet {
	// RewardGrant
	// What one Cash Out hands over to an account (docs/loot.md): the chain's DNA collected, its XP and
	// its parts (the picked-up ones first, then the cash-out's), and with SAVE_PROGRESSION the highest
	// chain index the run won (0: none; a lost run's grant carries only that). INFERRED: raising
	// chain_progression with the Cash Out and not at LevelComplete; the client does not show when the
	// original raised it.
	struct RewardGrant {
		int64_t dna = 0;
		uint32_t xpGain = 0;
		std::vector<Part> parts;
		uint32_t chainProgression = 0;

		bool Empty() const { return dna <= 0 && xpGain == 0 && parts.empty() && chainProgression == 0; }
	};

	// RewardCommit
	// Applies a grant to an account: DNA added (saturating at the u32 maximum), XP and level by
	// XpAward::Apply (XP capped at the client table's top, the level never lowered, at most 100), the
	// parts appended in the grant's order. Their API ids are their 1-based positions, so they are only
	// known here, at the commit. chain_progression becomes max(its own, the grant's capped at 72): never
	// lowered, and a grant of 0 leaves it. Gives whether anything changed.
	namespace RewardCommit {
		// The MapRoom's top (0x5177ac clamps p + 1 to 72) and the chain table's last index.
		constexpr uint32_t maxChainProgression = 72;

		bool Apply(Account& account, Parts& parts, const RewardGrant& grant);
	}

	// AccountView
	// The account fields a commit writes (but the parts), as committed (the pending grants not applied),
	// read together under the mailbox's mutex so that a player joining on the RakNet thread does not read
	// them while the HTTP thread's commit writes them.
	struct AccountView {
		uint32_t level = 1;
		uint32_t xp = 0;
		uint32_t dna = 0;
		uint32_t chainProgression = 0;
		// unlock_catalysts: the account's catalyst slots.
		uint32_t unlockCatalysts = 0;
	};

	// RewardMailbox
	// Between the game thread, which posts a grant at the Cash Out, and the HTTP thread, which commits it
	// to the account (exitGame, getAccount, getPartList, logout) before it answers. Guarded by its own
	// mutex; the account is only written by Commit, on the HTTP thread.
	class RewardMailbox {
		public:
			void Post(RewardGrant grant);
			// Applies every pending grant, in posting order, and empties the mailbox. Gives how many grants
			// changed the account.
			size_t Commit(Account& account, Parts& parts);
			size_t Pending() const;

			// The account's level and XP with the pending grants' XP on top (what the next cash-out panel
			// starts from when the last one is not committed yet).
			std::pair<uint32_t, uint32_t> ViewLevelAndXp(const Account& account) const;
			// The account's level, XP, DNA and chain_progression as committed, under the mutex.
			AccountView View(const Account& account) const;

		private:
			mutable std::mutex mMutex;
			std::vector<RewardGrant> mPending;
	};
}

#endif
