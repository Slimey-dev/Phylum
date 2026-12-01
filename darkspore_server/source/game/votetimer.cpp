// Include
#include "votetimer.h"

#include <algorithm>

// Game
namespace Game {
	void VoteTimer::Start(uint64_t nowMs, VoteKind kind, float seconds) {
		mStartMs = nowMs;
		mEndMs = nowMs + static_cast<uint64_t>(std::max(seconds, 0.f) * 1000.f);
		mNextResendMs = nowMs + firstResendMs;
		mKind = kind;
		mRunning = true;
		mExpired = false;
	}

	void VoteTimer::Stop() {
		mRunning = false;
	}

	float VoteTimer::RemainingSeconds(uint64_t nowMs) const {
		if (!mRunning || nowMs >= mEndMs) {
			return 0.f;
		}
		return (mEndMs - nowMs) / 1000.f;
	}

	bool VoteTimer::ResendDue(uint64_t nowMs) {
		if (!mRunning || mExpired || nowMs < mNextResendMs || nowMs >= mEndMs) {
			return false;
		}
		while (mNextResendMs <= nowMs) {
			mNextResendMs += resendEveryMs;
		}
		return true;
	}

	VoteTimeout VoteTimer::Expired(uint64_t nowMs, bool cashOut, bool deploy) {
		if (!mRunning || mExpired || nowMs < mEndMs) {
			return VoteTimeout::None;
		}
		mExpired = true;
		if (mKind == VoteKind::BetweenLevels && cashOut) {
			return VoteTimeout::CashOut;
		}
		if (mKind == VoteKind::PreRun && deploy) {
			return VoteTimeout::Deploy;
		}
		return VoteTimeout::None;
	}
}
