#ifndef _GAME_KILLTALLY_HEADER
#define _GAME_KILLTALLY_HEADER

// Include
#include <cstdint>
#include <unordered_set>

// Game
namespace Game {
	// KillTally
	// How much of what the director sent the heroes have killed, for nGameDirector.GetKillPercent
	// (0xa058f0 -> 0x9fb070), which DefeatAllMonsters scores and reports. The client works it out as
	// 1 - (A + B) / (N + A) over the director's spawn records, leaving out horde (5) and boss (9)
	// spawns (0x9fadc0), but its record pool is compiled out, so what A, B and N count is not known.
	// INFERRED: killed / (killed + alive) over the director's wander and spike spawns. Summons, hordes
	// and the boss are not counted. Spawn points the heroes never reached do not count either, since
	// the director spawns as they come near (docs/director.md).
	class KillTally {
		public:
			// A creature the director spawned. Hordes and the boss are not added (the client leaves them out).
			void AddSpawn(uint32_t id) {
				if (!mKilled.contains(id)) {
					mAlive.insert(id);
				}
			}

			// Any death; only a counted spawn changes the tally.
			void OnDeath(uint32_t id) {
				if (mAlive.erase(id) > 0) {
					mKilled.insert(id);
				}
			}

			// Brought back (a Zelem repair minion's resurrect): alive again. Object::OnResurrect calls it
			// through Instance::OnObjectRevived. INFERRED: the client's 0x9fb070 works the percent out from
			// the state at each call, but whether the original server un-counted a revive is not known.
			void OnRevived(uint32_t id) {
				if (mKilled.erase(id) > 0) {
					mAlive.insert(id);
				}
			}

			// A spawn removed without dying (a script deleting it) no longer counts either way. Nothing calls
			// it yet: no path that removes a living director spawn was found.
			void OnRemoved(uint32_t id) {
				mAlive.erase(id);
			}

			size_t GetKilled() const { return mKilled.size(); }
			size_t GetAlive() const { return mAlive.size(); }

			// 0 to 1. With nothing spawned yet it is 0 (INFERRED: the client's formula would divide 0
			// by 0; nothing fought earns no medal).
			float GetKillFraction() const {
				const auto total = mKilled.size() + mAlive.size();
				return total == 0 ? 0.f : static_cast<float>(mKilled.size()) / static_cast<float>(total);
			}

			void Clear() {
				mAlive.clear();
				mKilled.clear();
			}

		private:
			std::unordered_set<uint32_t> mAlive;
			std::unordered_set<uint32_t> mKilled;
	};
}

#endif
