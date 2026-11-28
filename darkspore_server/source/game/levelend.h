#ifndef _GAME_LEVELEND_HEADER
#define _GAME_LEVELEND_HEADER

// Include
#include <cstdint>

// Game
namespace Game {
	// BossState
	// The director's boss fields that end a level: mBossId (director+0x14) and mbBossComplete
	// (director+0x10), the director being simulator+0x558 (0x9bcfc0).
	class BossState {
		public:
			// nGameDirector.SetBossId (0xa05880; boss scripts call it), or the boss spawn.
			void SetBossId(uint32_t id) { mBossId = id; }
			uint32_t GetBossId() const { return mBossId; }

			// nGameDirector.IsBossDead (0xa05850 -> 0x706ac0: mov al, [ecx+0x10]).
			bool IsBossDead() const { return mBossDead; }

			// Answers whether this changed it, so the clients are told once. Who set the flag in retail
			// is server code (INFERRED: the boss's death).
			bool MarkBossDead() {
				if (mBossDead) {
					return false;
				}
				mBossDead = true;
				return true;
			}

			// Whether this object is the boss (0 never is).
			bool IsBoss(uint32_t id) const {
				return id != 0 && id == mBossId;
			}

			// Whether this death is the boss's and marked it dead.
			bool OnDeath(uint32_t id) {
				return IsBoss(id) && MarkBossDead();
			}

		private:
			uint32_t mBossId = 0;
			bool mBossDead = false;
	};

	// ReturnToShip
	// The client's RETURN TO SHIP button (HUD_BeamOut.swf, PlayerStatusUpdate 0x20 via 0x4e4f80, sent
	// once per level and offered only once mbBossComplete has held, 0x4e2740) does to the player's hero
	// what the exit's BeamOut does in its circle: BeamOutModifier, then LevelComplete beamOutTime later
	// (ability_beamout.lua). INFERRED: as the circle waits for every living hero, the level completes
	// once each player with a living hero has beamed out.
	class ReturnToShip {
		public:
			// ability_beamout.lua's beamOutTime: from BeamOutModifier to LevelComplete.
			static constexpr uint64_t completeDelayMs = 1000;

			// Answers whether this player's hero beams out now: the boss dead, the level still being
			// played, a living hero in the world, and not already.
			bool Request(uint8_t player, bool bossDead, bool playing, bool heroAlive) {
				if (!bossDead || !playing || !heroAlive || HasBeamedOut(player)) {
					return false;
				}
				mBeamedOut |= 1u << (player & 31);
				return true;
			}

			bool HasBeamedOut(uint8_t player) const { return (mBeamedOut >> (player & 31)) & 1; }

			// After a hero beamed out: once no other player has a living hero still out there,
			// LevelComplete is due completeDelayMs later.
			void OnBeamedOut(bool othersStillOut, uint64_t nowMs) {
				if (!othersStillOut && mCompleteAtMs == 0) {
					mCompleteAtMs = nowMs + completeDelayMs;
				}
			}

			// Answers true once, when LevelComplete is due.
			bool TakeComplete(uint64_t nowMs) {
				if (mCompleteAtMs == 0 || nowMs < mCompleteAtMs) {
					return false;
				}
				mCompleteAtMs = 0;
				return true;
			}

		private:
			uint32_t mBeamedOut = 0;
			uint64_t mCompleteAtMs = 0;
	};

	// LevelOutcome
	enum class LevelOutcome : uint8_t {
		Playing,
		// nGameSimulator.LevelComplete ran: the heroes beamed out after the boss.
		Completed,
		// Every hero of every player died.
		Failed
	};

	// LevelEnd
	// How the level ends, once: completed by the exit's LevelComplete, or failed when no player has a
	// hero alive. A failure waits a moment for the last death to play out (INFERRED, about 2-3 s: what
	// the original waited is not known); a hero brought back meanwhile calls it off.
	class LevelEnd {
		public:
			static constexpr uint64_t wipeDelayMs = 2500;

			// Answers whether the level was still being played, and so completes now.
			bool Complete() {
				if (mOutcome != LevelOutcome::Playing) {
					return false;
				}
				mOutcome = LevelOutcome::Completed;
				return true;
			}

			// Told whether any hero lives, each update. Answers true once, when the squad wipe has
			// lasted wipeDelayMs: the level is failed from then on.
			bool UpdateSquads(bool anyHeroAlive, uint64_t nowMs) {
				if (mOutcome != LevelOutcome::Playing || anyHeroAlive) {
					mWipeSince = 0;
					mWiped = false;
					return false;
				}
				if (!mWiped) {
					mWiped = true;
					mWipeSince = nowMs;
					return false;
				}
				if (nowMs - mWipeSince < wipeDelayMs) {
					return false;
				}
				mOutcome = LevelOutcome::Failed;
				return true;
			}

			LevelOutcome GetOutcome() const { return mOutcome; }
			bool IsOver() const { return mOutcome != LevelOutcome::Playing; }

		private:
			uint64_t mWipeSince = 0;
			LevelOutcome mOutcome = LevelOutcome::Playing;
			bool mWiped = false;
	};
}

#endif
