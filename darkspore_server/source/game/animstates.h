
#ifndef _GAME_ANIMSTATES_HEADER
#define _GAME_ANIMSTATES_HEADER

// Include
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Game
namespace Game {
	// AnimStates
	// What the client's animation state tables say about interrupting (Creatures.package, type
	// 0x00339479, written to data/serverdata/animstate/states.tsv by scripts/animstate_extract.py).
	//
	// The client's state player (0x4d8e70) starts a state over another animation only when the state has
	// shouldInterruptOthers; without it the request is dropped while an animation plays, and nothing asks
	// again. Eighteen death states are like that: the Zelem spacetime family's (zlm_minn_sp_3_death_melee,
	// ...) and every generic critical death but the melee one. A creature killed in the middle of its
	// attack animation then stood still until its body went (play test 2026-11-30: the white spider of
	// 1-2, "they die and just get stuck instead of playing the death animation").
	//
	// A state that also lacks shouldInterruptSelf is not restarted by a repeat of itself, so the server can
	// send such a death again until the animation before it is over (DeathAnimationResends).
	class AnimStates {
		public:
			struct Flags {
				bool interruptOthers = false;
				bool interruptSelf = false;
			};

			// The table the server reads once, from data/serverdata/animstate/states.tsv; empty without it.
			static AnimStates& Instance();

			// name, interruptOthers, interruptSelf (0 or 1), tab-separated, one state a line.
			static AnimStates Parse(std::string_view text);
			bool Load(const std::string& path);

			std::optional<Flags> Get(uint32_t state) const;
			// A known state that waits for the animation before it and that a repeat does not restart.
			bool CanBeSentAgain(uint32_t state) const;
			size_t Count() const { return mStates.size(); }

		private:
			std::unordered_map<uint32_t, Flags> mStates;
	};

	// DeathAnimationResends
	// The deaths to send again: every `intervalMs` for `spanMs` after the death, long enough for the
	// longest attack animation to end (INFERRED: the spiders' are 1.1 to 1.2 s).
	class DeathAnimationResends {
		public:
			static constexpr uint64_t intervalMs = 300;
			static constexpr uint64_t spanMs = 2100;

			struct Entry {
				uint32_t objectId = 0;
				uint32_t state = 0;
				uint64_t nextMs = 0;
				uint64_t untilMs = 0;
			};

			void Add(uint32_t objectId, uint32_t state, uint64_t nowMs);
			void Forget(uint32_t objectId);
			size_t Count() const { return mEntries.size(); }

			// Calls send(objectId, state) for each death that is due; keep(objectId, state) false ends one
			// (the body is gone, revived, or shows another state).
			template<typename Keep, typename Send>
			void Update(uint64_t nowMs, Keep&& keep, Send&& send) {
				for (size_t index = 0; index < mEntries.size();) {
					auto& entry = mEntries[index];
					if (!keep(entry.objectId, entry.state)) {
						mEntries.erase(mEntries.begin() + static_cast<std::ptrdiff_t>(index));
						continue;
					}
					if (nowMs >= entry.nextMs) {
						send(entry.objectId, entry.state);
						entry.nextMs += intervalMs;
					}
					if (entry.nextMs > entry.untilMs) {
						mEntries.erase(mEntries.begin() + static_cast<std::ptrdiff_t>(index));
						continue;
					}
					++index;
				}
			}

		private:
			std::vector<Entry> mEntries;
	};
}

#endif
