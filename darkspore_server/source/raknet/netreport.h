#ifndef _RAKNET_NET_REPORT_HEADER
#define _RAKNET_NET_REPORT_HEADER

// Include
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

// RakNet
namespace RakNet {
	// What RakNet's own statistics (RakPeer::GetStatistics, GetAveragePing) say of one client's link.
	struct LinkSample {
		int pingMs = -1;
		// Running totals, RakNetStatistics::runningTotal.
		uint64_t bytesPushed = 0;  // USER_MESSAGE_BYTES_PUSHED
		uint64_t bytesSent = 0;    // USER_MESSAGE_BYTES_SENT, reliable and unreliable
		uint64_t bytesResent = 0;  // USER_MESSAGE_BYTES_RESENT, reliable only
		uint64_t actualBytesSent = 0;
		uint64_t actualBytesReceived = 0;
		// Now.
		unsigned resendBufferMessages = 0;
		uint64_t resendBufferBytes = 0;
		unsigned sendBufferMessages = 0;
	};

	// NetReport
	// One "[NET]" line per client once a minute, from the server's loop, whether or not anything came
	// back. base3 counted send receipts instead, and its line never printed: the bundled RakNet 3.902
	// answers no UNRELIABLE_WITH_ACK_RECEIPT send (ReliabilityLayer.cpp gives such a message no message
	// number, so it is never in the resend list where ID_SND_RECEIPT_ACKED and _LOSS are made; only a
	// split message, upgraded to RELIABLE_WITH_ACK_RECEIPT, is answered), and the report ran only on a
	// receipt's arrival. So per-packet loss of an unreliable 0x91 or 0x95 cannot be seen with this
	// library. What can: resends of the reliable traffic, which crosses the same link. The line gives
	// the bytes resent against the reliable bytes the server sent (counted here, RakNet counts all
	// messages together), RakNet's buffers and the ping.
	// The resent share is APPROXIMATE (INFERRED): RakNet's resent bytes and the server's reliable byte
	// count are not the same quantity. RakNet counts dataBitLength, and an unreliable message bigger than
	// one datagram is split and upgraded to RELIABLE (ReliabilityLayer.cpp, the split path), so its
	// resends land in USER_MESSAGE_BYTES_RESENT while the server counted it as unreliable; SendBroadcast
	// is not counted per client at all. So `resent` can run high, even past 100%; `resentOfAll` (against
	// every user byte RakNet sent) is its lower bound.
	class NetReport {
		public:
			static constexpr uint64_t reportMs = 60000;

			// A message the server sent this client; `reliable` for any RELIABLE* send.
			void CountSent(uint8_t clientId, bool reliable, size_t bytes);

			// Due at the client's first call, so a line shows soon after it connects, then once a minute.
			bool Due(uint8_t clientId, uint64_t nowMs) const;
			// The line for the time since the last one (or since the first send). No sample: RakNet had no
			// statistics for the client (unknown address or closing).
			std::string Report(uint8_t clientId, uint64_t nowMs, const std::optional<LinkSample>& sample);

			void Forget(uint8_t clientId);

		private:
			struct Entry {
				uint64_t lastReportMs = 0;
				bool reported = false;
				uint64_t reliableBytes = 0;
				uint64_t reliableMessages = 0;
				uint64_t unreliableMessages = 0;
				LinkSample last;
			};
			std::map<uint8_t, Entry> mEntries;
	};
}

#endif
