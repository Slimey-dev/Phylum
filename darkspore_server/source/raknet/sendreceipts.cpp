
// Include
#include "sendreceipts.h"

// RakNet
namespace RakNet {
	// SendReceipts
	void SendReceipts::Sent(uint32_t receipt, uint8_t packetId, uint64_t nowMs) {
		mPending[receipt] = { packetId, nowMs };
		if (nowMs - mLastPrune >= forgetMs) {
			Prune(nowMs);
		}
	}

	std::optional<uint8_t> SendReceipts::Acked(uint32_t receipt) {
		const auto id = Take(receipt);
		if (id) {
			++mCounts[*id].acked;
		}
		return id;
	}

	std::optional<uint8_t> SendReceipts::Lost(uint32_t receipt) {
		const auto id = Take(receipt);
		if (id) {
			++mCounts[*id].lost;
		}
		return id;
	}

	std::optional<uint8_t> SendReceipts::Take(uint32_t receipt) {
		const auto it = mPending.find(receipt);
		if (it == mPending.end()) {
			return std::nullopt;
		}
		const auto id = it->second.packetId;
		mPending.erase(it);
		return id;
	}

	void SendReceipts::Prune(uint64_t nowMs) {
		mLastPrune = nowMs;
		std::erase_if(mPending, [nowMs](const auto& entry) { return nowMs - entry.second.sentMs > forgetMs; });
	}
}
