#ifndef _RAKNET_SEND_RECEIPTS_HEADER
#define _RAKNET_SEND_RECEIPTS_HEADER

// Include
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>

// RakNet
namespace RakNet {
	// SendReceipts
	// What became of the packets sent UNRELIABLE_WITH_ACK_RECEIPT: RakNet answers each with
	// ID_SND_RECEIPT_ACKED or ID_SND_RECEIPT_LOSS and its receipt number, which the server used to
	// ignore, so a play test could not show whether a walk's one 0x91 (ObjectPlayerMove) was lost.
	// Counted by packet id, and reported once a minute while there are receipts.
	class SendReceipts {
		public:
			// A receipt with no answer by then is forgotten (counted as neither).
			static constexpr uint64_t forgetMs = 30000;
			static constexpr uint64_t reportMs = 60000;

			void Sent(uint32_t receipt, uint8_t packetId, uint64_t nowMs);
			// The packet id of an answered receipt, if it was known.
			std::optional<uint8_t> Acked(uint32_t receipt);
			std::optional<uint8_t> Lost(uint32_t receipt);

			// A line of the counts since the last one, once reportMs has passed; packetName names an id.
			template<typename Name>
			std::optional<std::string> Report(uint64_t nowMs, Name&& packetName) {
				if (mLastReport == 0) {
					mLastReport = nowMs;
				}
				if (nowMs - mLastReport < reportMs || mCounts.empty()) {
					return std::nullopt;
				}
				mLastReport = nowMs;
				Prune(nowMs);
				std::string line = "[NET] receipts lost/acked:";
				for (const auto& [id, counts] : mCounts) {
					line += " " + std::string(packetName(id)) + "=" + std::to_string(counts.lost) + "/" + std::to_string(counts.acked);
				}
				mCounts.clear();
				return line;
			}

			struct Counts {
				uint64_t acked = 0;
				uint64_t lost = 0;
			};
			const std::map<uint8_t, Counts>& GetCounts() const { return mCounts; }

		private:
			void Prune(uint64_t nowMs);
			std::optional<uint8_t> Take(uint32_t receipt);

			struct Pending {
				uint8_t packetId = 0;
				uint64_t sentMs = 0;
			};
			std::unordered_map<uint32_t, Pending> mPending;
			std::map<uint8_t, Counts> mCounts;
			uint64_t mLastReport = 0;
			uint64_t mLastPrune = 0;
	};
}

#endif
