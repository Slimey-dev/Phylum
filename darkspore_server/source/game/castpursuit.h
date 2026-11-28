#ifndef _GAME_CAST_PURSUIT_HEADER
#define _GAME_CAST_PURSUIT_HEADER

// Include
#include <cstdint>
#include <optional>
#include <unordered_map>

// Game
namespace Game {
	// CastPursuit
	// A hero's cast of a "shouldPursue" ability at a target out of its range does not run. The server
	// answers "pursue": the client walks the hero to the target and sends the same cast again on
	// arrival (Darkspin, from the client's sub_9E0660) without the target, which the chase remembers.
	// That arrival runs wherever the hero is, so a moving target cannot cause an endless chase.
	//
	// The arrival is known by its sync byte. Confirmed in the client: the type-8 handler (0x4d64d0 case 8)
	// copies the reply's sync byte into its pursuit slot (+0x38) without comparing it to the request's, the
	// arrival check 0x4d5f50 passes +0x38 as the sync of the retry it builds (0x4d53c0: target 0, flag byte
	// +0x4c 1), and any type 1 clears the slot (+0x34 and +0x38) whatever its sync (case 1). The server's
	// type 8 carries the request's sync, so the retry carries the chase's. Its ability index the client
	// picks again (0x4d50e0, the first of the 9 bar slots with the same id), so it can name another slot
	// than the request did: the chase keeps what was asked.
	class CastPursuit {
		public:
			// How long a chase waits for its retry. INFERRED: a server choice, not read from the client (the
			// client's pursuit has no timer of its own that was found; it ends with a type 1, 2, 3 or 4).
			static constexpr uint64_t timeoutMs = 8000;
			// Metres beyond range a repeat cast at the chased target still runs (Darkspin's redirect is 0.75).
			static constexpr float slack = 1.f;

			struct Cast {
				uint32_t casterId = 0;
				uint32_t abilityId = 0;
				uint32_t targetId = 0;
				// The request's sync byte, ability index and rank.
				uint8_t sync = 0;
				uint32_t index = 0;
				int32_t rank = 0;
				bool shouldPursue = false;
				// The ability's range, and the gap between the caster's and the target's edges.
				float range = 0;
				float gap = 0;
			};

			enum class Decision { Run, Pursue };

			struct Answer {
				Decision decision = Decision::Run;
				// The target the cast runs at: the chased one for a retry that came without one.
				uint32_t targetId = 0;
			};

			// What a chase was asked for.
			struct Chase {
				uint32_t abilityId = 0;
				uint32_t targetId = 0;
				uint8_t sync = 0;
				uint32_t index = 0;
				int32_t rank = 0;
				uint64_t untilMs = 0;
				// The hero moved or stopped since (EndByMove).
				bool endedByMove = false;
			};

			Answer Decide(const Cast& cast, uint64_t nowMs);

			// The live chase of this hero that a retry with this sync arrives for.
			std::optional<Chase> Find(uint32_t casterId, uint8_t sync, uint64_t nowMs) const;

			// The hero cast something else, swapped or died: a later retry is a new cast.
			void Forget(uint32_t casterId);
			// The hero's own move or stop (type 3 or 4). Its client cleared its pursuit slot as it applied it
			// (0x4e5b90 cases 3 and 4 end at 0x4d50d0, which zeroes +0x34/+0x38 of the slot at global+0x50),
			// and a request it had sent but not predicted yet stays queued through the move (0x4dfa50 drops
			// only an unsent index-0 one). Such a request is predicted when its cooldown's last 250 ms pass
			// (0x4df1f0 returns 2 until then), and judged out of range it fills the slot again with its sync
			// and walks (0x4d5a90 result 3). So a retry for this sync after the move means the client is
			// pursuing that request now: the chase is kept for it (play test 2026-11-28 evening, sync 210,
			// the Rogue reached 559 and got "chase ended").
			// INFERRED (server rules, not from the client): the marked chase lasts until a newer request
			// (Decide), a swap or a death (Forget), a type 2 for its sync, or timeoutMs, whichever comes first;
			// and a marked chase gives no repeat slack (the player walked off). The client addresses above show
			// only that the queued request is pursued again after the move. For a stop (type 4) the queued
			// request is assumed to survive the same way (0x4e5b90 case 4 also ends at 0x4d50d0), which no play
			// test has shown yet: only a retry after a type 3 move was logged.
			void EndByMove(uint32_t casterId);
			// Only the chase with this sync (a type 2 for it ends the client's pursuit, 0x4d64d0 case 2).
			void Forget(uint32_t casterId, uint8_t sync);

		private:
			std::unordered_map<uint32_t, Chase> mChases;
	};
}

#endif
