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
	// once per level, game+0x3da8, and offered only once mbBossComplete has held, 0x4e2740) is the way
	// out of a won level: BeamOutModifier on the player's hero, then LevelComplete beamOutTime later
	// (ability_beamout.lua). The game-server code in Darkspore.exe (0x9be5e0 -> 0x9be450) requests
	// BeamOutModifier on whatever hero is deployed, alive or not, and keeps nothing.
	// INFERRED, Phylum's own rules: a click while the player's hero is dead or in reserve is kept and
	// honoured once a living hero is deployed (the client does not send it again, and what
	// BeamOutModifier does to a corpse is not known); and as the exit's circle waits only for living
	// heroes, the level completes once no player that has not beamed out has a living hero deployed.
	class ReturnToShip {
		public:
			// ability_beamout.lua's beamOutTime: from BeamOutModifier to LevelComplete.
			static constexpr uint64_t completeDelayMs = 1000;

			// Answers whether this player's hero beams out now: the boss dead, the level still being
			// played, a living hero in the world, and not already. A click with the boss dead and the
			// level on but no living hero is kept (IsPending) for a later call.
			bool Request(uint8_t player, bool bossDead, bool playing, bool heroAlive) {
				if (!bossDead || !playing || HasBeamedOut(player)) {
					return false;
				}
				if (!heroAlive) {
					mPending |= Bit(player);
					return false;
				}
				mPending &= ~Bit(player);
				mBeamedOut |= Bit(player);
				return true;
			}

			bool HasBeamedOut(uint8_t player) const { return (mBeamedOut & Bit(player)) != 0; }
			bool AnyBeamedOut() const { return mBeamedOut != 0; }
			// A click made while the player had no living hero, not yet honoured.
			bool IsPending(uint8_t player) const { return (mPending & Bit(player)) != 0; }

			// After a beam-out and on each later update, with a bit (Bit) for each player that has a
			// living hero deployed: once a hero has beamed out and no player that has not still has a
			// living hero out there, LevelComplete is due completeDelayMs later. Once.
			void Update(uint32_t livingHeroes, uint64_t nowMs) {
				if (mBeamedOut == 0 || mScheduled || (livingHeroes & ~mBeamedOut) != 0) {
					return;
				}
				mScheduled = true;
				mCompleteAtMs = nowMs + completeDelayMs;
			}

			// Answers true once, when LevelComplete is due.
			bool TakeComplete(uint64_t nowMs) {
				if (mCompleteAtMs == 0 || nowMs < mCompleteAtMs) {
					return false;
				}
				mCompleteAtMs = 0;
				return true;
			}

			static uint32_t Bit(uint8_t player) { return 1u << (player & 31); }

		private:
			uint32_t mBeamedOut = 0;
			uint32_t mPending = 0;
			uint64_t mCompleteAtMs = 0;
			bool mScheduled = false;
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
	// How the level ends, once: completed by LevelComplete (RETURN TO SHIP, or the exit's circle with
	// EXIT_CIRCLE on), or failed when no player has a hero alive. A failure waits a moment for the
	// last death to play out (INFERRED, about 2-3 s: what the original waited is not known); a hero
	// brought back meanwhile calls it off.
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
