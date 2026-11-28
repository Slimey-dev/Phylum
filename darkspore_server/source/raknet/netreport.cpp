
// Include
#include "netreport.h"

#include <format>

// RakNet
namespace RakNet {
	// NetReport
	void NetReport::CountSent(uint8_t clientId, bool reliable, size_t bytes) {
		auto& entry = mEntries[clientId];
		if (reliable) {
			entry.reliableBytes += bytes;
			++entry.reliableMessages;
		} else {
			++entry.unreliableMessages;
		}
	}

	bool NetReport::Due(uint8_t clientId, uint64_t nowMs) const {
		const auto it = mEntries.find(clientId);
		if (it == mEntries.end() || !it->second.reported) {
			return true;
		}
		return nowMs - it->second.lastReportMs >= reportMs;
	}

	std::string NetReport::Report(uint8_t clientId, uint64_t nowMs, const std::optional<LinkSample>& sample) {
		auto& entry = mEntries[clientId];
		const uint64_t seconds = entry.reported ? (nowMs - entry.lastReportMs) / 1000 : 0;

		std::string line = std::format("[NET] client={} s={} messages reliable/unreliable={}/{}", clientId, seconds,
			entry.reliableMessages, entry.unreliableMessages);
		if (sample) {
			const auto delta = [](uint64_t now, uint64_t last) { return now >= last ? now - last : now; };
			const uint64_t resent = delta(sample->bytesResent, entry.last.bytesResent);
			const uint64_t sent = delta(sample->bytesSent, entry.last.bytesSent);
			// Resends over the reliable bytes sent: loss on the link as the reliable traffic sees it
			// (a resend after an ack that came late counts too). APPROXIMATE (INFERRED, see NetReport):
			// RakNet resends a split unreliable message as reliable, counted here as unreliable, so this
			// share can run high, even past 100%. resentOfAll divides by every user byte RakNet sent
			// instead, a lower bound.
			const auto share = [](uint64_t part, uint64_t whole) {
				return whole > 0 ? 100.0 * static_cast<double>(part) / static_cast<double>(whole) : 0.0;
			};
			line += std::format(" ping={}ms reliableBytes={} resentBytes={} resent={:.1f}% resentOfAll={:.1f}% pushedBytes={} sentBytes={} wireOut={} wireIn={} resendBuffer={}/{} sendBuffer={}",
				sample->pingMs, entry.reliableBytes, resent, share(resent, entry.reliableBytes), share(resent, sent),
				delta(sample->bytesPushed, entry.last.bytesPushed), sent,
				delta(sample->actualBytesSent, entry.last.actualBytesSent), delta(sample->actualBytesReceived, entry.last.actualBytesReceived),
				sample->resendBufferMessages, sample->resendBufferBytes, sample->sendBufferMessages);
			entry.last = *sample;
		} else {
			line += " stats=none";
		}

		entry.reported = true;
		entry.lastReportMs = nowMs;
		entry.reliableBytes = 0;
		entry.reliableMessages = 0;
		entry.unreliableMessages = 0;
		return line;
	}

	void NetReport::Forget(uint8_t clientId) {
		mEntries.erase(clientId);
	}
}
