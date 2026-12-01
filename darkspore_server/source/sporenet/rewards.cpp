
// Include
#include "rewards.h"

#include "game/xpaward.h"

#include <algorithm>
#include <limits>

// SporeNet
namespace SporeNet {
	bool RewardCommit::Apply(Account& account, Parts& parts, const RewardGrant& grant) {
		bool changed = false;
		if (grant.dna > 0) {
			const uint64_t total = static_cast<uint64_t>(account.dna) + static_cast<uint64_t>(grant.dna);
			const auto dna = static_cast<uint32_t>(std::min<uint64_t>(total, std::numeric_limits<uint32_t>::max()));
			changed = changed || dna != account.dna;
			account.dna = dna;
		}
		if (grant.xpGain > 0) {
			const auto result = Game::XpAward::Apply(account.level, account.xp, grant.xpGain);
			changed = changed || result.level != account.level || result.xp != account.xp;
			account.level = result.level;
			account.xp = result.xp;
		}
		for (const auto& part : grant.parts) {
			parts.AddPart(part);
			changed = true;
		}
		// The highest level cleared (SAVE_PROGRESSION): raised only, never past the MapRoom's top. An
		// account already above 72 (by hand) keeps its value.
		const auto progression = std::min(grant.chainProgression, RewardCommit::maxChainProgression);
		if (progression > account.chainProgression) {
			account.chainProgression = progression;
			changed = true;
		}
		return changed;
	}

	void RewardMailbox::Post(RewardGrant grant) {
		if (grant.Empty()) {
			return;
		}
		std::lock_guard lock(mMutex);
		mPending.push_back(std::move(grant));
	}

	size_t RewardMailbox::Commit(Account& account, Parts& parts) {
		std::lock_guard lock(mMutex);
		size_t applied = 0;
		for (const auto& grant : mPending) {
			applied += RewardCommit::Apply(account, parts, grant) ? 1 : 0;
		}
		mPending.clear();
		return applied;
	}

	size_t RewardMailbox::Pending() const {
		std::lock_guard lock(mMutex);
		return mPending.size();
	}

	std::pair<uint32_t, uint32_t> RewardMailbox::ViewLevelAndXp(const Account& account) const {
		std::lock_guard lock(mMutex);
		uint32_t level = account.level;
		uint32_t xp = account.xp;
		for (const auto& grant : mPending) {
			const auto result = Game::XpAward::Apply(level, xp, grant.xpGain);
			level = result.level;
			xp = result.xp;
		}
		return { level, xp };
	}

	AccountView RewardMailbox::View(const Account& account) const {
		std::lock_guard lock(mMutex);
		AccountView view;
		view.level = account.level;
		view.xp = account.xp;
		view.dna = account.dna;
		view.chainProgression = account.chainProgression;
		view.unlockCatalysts = account.unlockCatalysts;
		return view;
	}
}
