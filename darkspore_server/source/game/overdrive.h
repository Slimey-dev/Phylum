
#ifndef _GAME_OVERDRIVE_HEADER
#define _GAME_OVERDRIVE_HEADER

// Include
#include <cstdint>

// Game
namespace Game {
	// A player's overdrive: the meter (LabsPlayer mEnergyPoints, client player +0x123c), whether it runs
	// (mbIsCharged, +0x1244) and whether it is locked (mbLockedOverdrive, +0x136c).
	//
	// From the client: a player starts at 20 (0x9c33ed) and may start overdrive at 100, when it is not
	// locked and not running (CanUseOverdrive, 0x9c29f0); nPlayer.UnlockOverdrive unlocks it and fills the
	// meter (0xa051be); nPlayer.StartOverdrive sets it running (0x9c34e0); IsOverdriveActive is the running
	// flag (0x9c2a20). The HUD's button sends action command 6 (0x4e84f0).
	//
	// INFERRED, the server's own choice (the client holds nothing of it): how the meter fills (a kill by
	// the player's heroes or their pets, killGain each, scaled by the hero's OverdriveBuildup), and how
	// long it runs (baseSeconds, scaled by OverdriveDuration), the meter draining to 0 meanwhile.
	struct OverdriveMeter {
		static constexpr float startEnergy = 20.f;
		static constexpr float fullEnergy = 100.f;
		static constexpr float killGain = 3.3f;
		static constexpr float baseSeconds = 15.f;
		// The chain level whose tutorial job unlocks it: 2-1.
		static constexpr uint32_t unlockLevelIndex = 5;

		float energy = startEnergy;
		bool active = false;
		bool locked = false;

		// Locked until 2-1 has been beaten, unless the unlocks are off (ABILITY_UNLOCKS) or it is forced open.
		static bool LockedAtStart(uint32_t chainProgression, bool unlocksOn, bool forcedOpen);

		bool CanUse() const;
		// A kill counted for this player. buildup is the hero's OverdriveBuildup. True when the meter moved.
		bool OnKill(float buildup);
		// False when it may not start.
		bool Start();
		// One tick while it runs. duration is the hero's OverdriveDuration. True when it has just ended.
		bool Tick(float seconds, float duration);
		// Ends it at once (the hero died, the level ended). True when it was running.
		bool End();
		void Unlock();
	};
}

#endif
