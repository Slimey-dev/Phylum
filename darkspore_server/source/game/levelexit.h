#ifndef _GAME_LEVELEXIT_HEADER
#define _GAME_LEVELEXIT_HEADER

// Include
#include "predefined.h"
#include "level.h"

#include <cstdint>
#include <vector>

// Game
namespace Game {
	class Instance;

	// LevelExit
	// The level's way out, which is game data, not engine code: the marker LevelExitPoint (in 1-1's
	// zelems_1_design_spawners, beside SpawnPoint_DirectorBoss) is an AI agent that only the server
	// runs. Its noun has no network component, so the client never sees it. Its one phase
	// (LevelExitPoint.Phase) has one gambit: when BossDead holds, cast BeamOut, whose script puts the
	// beam-out circle down, waits for the heroes and calls nGameSimulator.LevelComplete.
	// The shipped Condition_BossDead.lua always gives false, so in the game as shipped the gambit never
	// fires: RETURN TO SHIP is the way out (INFERRED that the original never opened the exit; only 8 of
	// the 24 campaign levels have this marker). With EXIT_CIRCLE on the engine answers BossDead from
	// the director's boss flag instead, and this class runs that gambit whatever AI_MOBS says, once a
	// second (the brain is not needed for it), and casts each exit's ability once.
	class LevelExit {
		public:
			static constexpr uint64_t checkMilliseconds = 1000;

			explicit LevelExit(Instance& game);

			// Makes the agent of each LevelExitPoint marker, kept off every client.
			void Create(const std::vector<MarkerPtr>& markers);
			// An exit agent made some other way (the self-check places one by hand).
			void Add(const ObjectPtr& agent);

			// Checks each exit's gambits, at most once a second.
			void Update(uint64_t nowMs);

			const std::vector<ObjectPtr>& GetAgents() const { return mAgents; }
			bool HasCast() const;

			// The noun of the level's exit markers.
			static uint32_t NounId();

		private:
			// Casts the first gambit of the agent's phase whose condition holds. Answers whether it cast.
			bool RunGambits(const ObjectPtr& agent);

		private:
			Instance& mGame;
			std::vector<ObjectPtr> mAgents;
			std::vector<bool> mCast;
			uint64_t mNextCheckMs = 0;
	};
}

#endif
