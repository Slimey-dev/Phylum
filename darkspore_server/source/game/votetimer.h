
#ifndef _GAME_VOTETIMER_HEADER
#define _GAME_VOTETIMER_HEADER

// Include
#include <cstdint>

// Game
namespace Game {
	// One client's chain vote countdown (docs/campaign.md). The client's flash counts down by itself and
	// sends nothing at 0 (Planet_Room.swf): what happens then is the server's. ChainVote subtype 1 sets the
	// countdown (0x449290); sent before the planet screen exists it only sets the starting value, so it is
	// sent again once the screen is up, then now and then to keep the clocks together.
	enum class VoteKind : uint8_t {
		// The first planet: "DEPLOYMENT IN:" (PlanetScreen 0x0b5cf1c7).
		PreRun,
		// After a won level: "Time until automatic Reward" (SporeLabsChainLevelSelect 0x092f6a8b).
		BetweenLevels,
	};

	enum class VoteTimeout : uint8_t {
		None,
		// Deploy the selected squad (INFERRED from "DEPLOYMENT IN:").
		Deploy,
		// Cash out (INFERRED from "Time until automatic Reward").
		CashOut,
	};

	// CHAIN_VOTE_SECONDS with a floor of 10 s (a Phylum choice): a 0 or 1 would end the vote at once.
	constexpr uint32_t minVoteSeconds = 10;
	constexpr uint32_t ClampVoteSeconds(uint32_t seconds) { return seconds < minVoteSeconds ? minVoteSeconds : seconds; }

	class VoteTimer {
		public:
			// INFERRED cadence: once 2 s after the start (the planet screen exists by then), then every 30 s.
			static constexpr uint64_t firstResendMs = 2'000;
			static constexpr uint64_t resendEveryMs = 30'000;

			void Start(uint64_t nowMs, VoteKind kind, float seconds);
			void Stop();
			bool IsRunning() const { return mRunning; }
			VoteKind GetKind() const { return mKind; }
			uint64_t GetEndMs() const { return mEndMs; }
			uint64_t GetLengthMs() const { return mEndMs - mStartMs; }

			float RemainingSeconds(uint64_t nowMs) const;
			// Whether subtype 1 should go again now; true once per due time.
			bool ResendDue(uint64_t nowMs);
			// What the countdown's end does, once: cash out between levels when cashOut is on, deploy before
			// a run when deploy is on. Nothing before the end, after a Stop, or a second time.
			VoteTimeout Expired(uint64_t nowMs, bool cashOut, bool deploy);

		private:
			uint64_t mStartMs = 0;
			uint64_t mEndMs = 0;
			uint64_t mNextResendMs = 0;
			VoteKind mKind = VoteKind::PreRun;
			bool mRunning = false;
			bool mExpired = false;
	};
}

#endif
