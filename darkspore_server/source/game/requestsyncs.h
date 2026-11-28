#ifndef _GAME_REQUEST_SYNCS_HEADER
#define _GAME_REQUEST_SYNCS_HEADER

// Include
#include <array>
#include <cstdint>

// Game
namespace Game {
	// RequestSyncs
	// The sync bytes of a client's requests the server answered lately, by answer. The client's sync
	// counter (0x1119510) only moves when it makes a new request (0x4dfbe0, 0x4dfb40), is shared by all
	// its heroes and skips 0, so a sync seen again within a few seconds is the same request sent again:
	// the pursuit arrival 0x4d5f50 can send its retry twice (its slot +0x34 refilled by 0x4d5a90's local
	// range check, result 3, before the type 1 for it came), and a request the client judged out of range
	// itself is retried though the server already ran it.
	class RequestSyncs {
		public:
			enum class Answer : uint8_t { Accepted, Pursued };

			// How long an answer counts, in the game's milliseconds (Instance::GetTime, the clock the chase
			// counts its 8 s with). INFERRED: a wrap of the 255 syncs in 3 s needs a request every 12 ms; a
			// pursuit's retry comes within the chase's 8 s (CastPursuit::timeoutMs).
			static constexpr uint64_t acceptedMs = 3000;
			static constexpr uint64_t pursuedMs = 8000;

			void Record(uint8_t sync, Answer answer, uint64_t nowMs);
			bool Was(uint8_t sync, Answer answer, uint64_t nowMs) const;

			// The shape of 0x4d53c0's retry: target 0 and the flag byte (+0x4c) 1, the 3 bytes above it
			// stack garbage. Fresh requests can have it too (a ground-aimed basic), so only with a known
			// sync is it a retry.
			static bool IsRetryShape(uint32_t targetId, uint32_t unk);

		private:
			struct Times {
				uint64_t accepted = 0;
				uint64_t pursued = 0;
				bool hasAccepted = false;
				bool hasPursued = false;
			};
			std::array<Times, 256> mTimes {};
	};
}

#endif
