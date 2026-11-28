
// Include
#include "castpursuit.h"

// Game
namespace Game {
	// CastPursuit
	CastPursuit::Answer CastPursuit::Decide(const Cast& cast, uint64_t nowMs) {
		const auto chase = mChases.find(cast.casterId);
		// The client's arrival comes without a target and with the chase's sync. One that names a target
		// is the player casting again, which is checked like any cast; one with another sync is a new
		// request (a ground-aimed basic is also sent with target 0).
		const bool retry = chase != mChases.end() &&
			chase->second.sync == cast.sync &&
			cast.targetId == 0 &&
			nowMs <= chase->second.untilMs;
		const uint32_t chasedTarget = chase != mChases.end() ? chase->second.targetId : 0;
		const bool movedSince = chase != mChases.end() && chase->second.endedByMove;
		if (chase != mChases.end()) {
			mChases.erase(chase);
		}

		if (retry) {
			return { Decision::Run, chasedTarget };
		}

		// The player casting at the chased target again gets a little slack, so a hero that stopped
		// just short is not sent walking again and again.
		const bool chasedAgain = chasedTarget != 0 && chasedTarget == cast.targetId && !movedSince;
		const float range = cast.range + (chasedAgain ? slack : 0.f);
		const bool outOfRange = cast.shouldPursue && cast.targetId != 0 && cast.range > 0 && cast.gap > range;
		if (!outOfRange) {
			return { Decision::Run, cast.targetId };
		}

		mChases[cast.casterId] = { cast.abilityId, cast.targetId, cast.sync, cast.index, cast.rank, nowMs + timeoutMs };
		return { Decision::Pursue, cast.targetId };
	}

	std::optional<CastPursuit::Chase> CastPursuit::Find(uint32_t casterId, uint8_t sync, uint64_t nowMs) const {
		const auto chase = mChases.find(casterId);
		if (chase == mChases.end() || chase->second.sync != sync || nowMs > chase->second.untilMs) {
			return std::nullopt;
		}
		return chase->second;
	}

	void CastPursuit::Forget(uint32_t casterId) {
		mChases.erase(casterId);
	}

	void CastPursuit::EndByMove(uint32_t casterId) {
		if (const auto chase = mChases.find(casterId); chase != mChases.end()) {
			chase->second.endedByMove = true;
		}
	}

	void CastPursuit::Forget(uint32_t casterId, uint8_t sync) {
		if (const auto chase = mChases.find(casterId); chase != mChases.end() && chase->second.sync == sync) {
			mChases.erase(chase);
		}
	}
}
