
// Include
#include "requestsyncs.h"

// Game
namespace Game {
	// RequestSyncs
	void RequestSyncs::Record(uint8_t sync, Answer answer, uint64_t nowMs) {
		auto& times = mTimes[sync];
		if (answer == Answer::Accepted) {
			times.accepted = nowMs;
			times.hasAccepted = true;
		} else {
			times.pursued = nowMs;
			times.hasPursued = true;
		}
	}

	bool RequestSyncs::Was(uint8_t sync, Answer answer, uint64_t nowMs) const {
		const auto& times = mTimes[sync];
		if (answer == Answer::Accepted) {
			return times.hasAccepted && nowMs >= times.accepted && nowMs - times.accepted <= acceptedMs;
		}
		return times.hasPursued && nowMs >= times.pursued && nowMs - times.pursued <= pursuedMs;
	}

	bool RequestSyncs::IsRetryShape(uint32_t targetId, uint32_t unk) {
		return targetId == 0 && (unk & 0xFF) == 1;
	}
}
