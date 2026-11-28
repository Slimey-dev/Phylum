#ifndef _GAME_LEVELCLOCK_HEADER
#define _GAME_LEVELCLOCK_HEADER

// Include
#include <cstdint>

// Game
namespace Game {
	// LevelClock
	// The level's objective time: what the HUD clock shows and what FinishLevelQuickly scores. The
	// client has it only from GameState 0x8A's second u64 (reader 0x537ce0 -> simulator+0x10, clock
	// 0x423130, nGameSimulator.GetGameObjectiveCompletionTime 0xa05bc0), so it moves only as the server
	// sends it. It counts from the level's start (GameStart) and stops when the level is complete.
	class LevelClock {
		public:
			// Only the first start counts: every arriving player's GameStart would restart it.
			void Start(uint64_t nowMs) {
				if (!mStarted) {
					mStarted = true;
					mStartMs = nowMs;
				}
			}

			// Only the first freeze counts, and only once started.
			void Freeze(uint64_t nowMs) {
				if (mStarted && !mFrozen) {
					mFrozen = true;
					mFrozenMs = nowMs < mStartMs ? 0 : nowMs - mStartMs;
				}
			}

			bool IsStarted() const { return mStarted; }
			bool IsFrozen() const { return mFrozen; }

			// 0 before the start.
			uint64_t ElapsedMs(uint64_t nowMs) const {
				if (!mStarted) {
					return 0;
				}
				if (mFrozen) {
					return mFrozenMs;
				}
				return nowMs < mStartMs ? 0 : nowMs - mStartMs;
			}

		private:
			uint64_t mStartMs = 0;
			uint64_t mFrozenMs = 0;
			bool mStarted = false;
			bool mFrozen = false;
	};
}

#endif
