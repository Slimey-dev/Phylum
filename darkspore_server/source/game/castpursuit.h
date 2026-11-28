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
			};

			Answer Decide(const Cast& cast, uint64_t nowMs);

			// The live chase of this hero that a retry with this sync arrives for.
			std::optional<Chase> Find(uint32_t casterId, uint8_t sync, uint64_t nowMs) const;

			// The hero cast something else, moved, swapped or died: a later retry is a new cast.
			void Forget(uint32_t casterId);
			// Only the chase with this sync (a type 2 for it ends the client's pursuit, 0x4d64d0 case 2).
			void Forget(uint32_t casterId, uint8_t sync);

		private:
			std::unordered_map<uint32_t, Chase> mChases;
	};
}

#endif
