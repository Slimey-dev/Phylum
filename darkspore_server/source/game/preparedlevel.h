
#ifndef _GAME_PREPAREDLEVEL_HEADER
#define _GAME_PREPAREDLEVEL_HEADER

// Include
#include "director.h"
#include "level.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Game
namespace Game {
	class NavMesh;

	// One chain level read into everything its start needs, without touching the running level
	// (Instance::PrepareLevel, docs/campaign.md). The vote before a level is the only preload of its
	// enemies and leader (the level unload empties the preload set, 0x501b80), so the vote is built from
	// this, and the level then spawns this pool and this leader, so that what spawns is what was
	// preloaded (INFERRED that the client would mishandle a leader it did not preload).
	struct PreparedLevel {
		uint32_t index = 0;
		std::string name;
		Level level;
		std::shared_ptr<const NavMesh> navMesh;
		std::vector<glm::vec3> spawnPoints;
		DirectorPool pool {};
		uint32_t difficulty = 1;
		bool firstVisit = true;
		// The six enemies the vote names and preloads (0x11): three minions, then three specials.
		std::array<uint32_t, 6> nouns {};
		// The final fight's leader (boss or captain) and the planet agent: the vote's 0x29 preload.
		uint32_t leader = 0;
		uint32_t agent = 0;
		// HORDE_EVERY_LEVEL: GamePrepareForStart's variant seed, the attempt it took and the horde markerset its
		// roll draws (game/markersetroll.h, PickHordeSeed). 0: the level's first seed, as before.
		uint32_t markersetSeed = 0;
		uint32_t markersetAttempt = 0;
		std::string hordeMarkerset;
		// A next level's own director stream, which becomes the instance's at the move (none for a run's
		// first level, which is prepared on the instance's own stream).
		std::optional<DefaultDirectorRandom> stream;
		uint64_t prepareMs = 0;
	};

	// The seed of a next level's director stream: FNV-1 of the game's director seed and the level's index,
	// so it is the same for the same game seed and never draws from the running level's stream. A Phylum
	// choice (INFERRED): what the original server drew is not known.
	uint32_t NextLevelSeed(uint32_t directorSeed, uint32_t index);
	// The leader stream's seed, likewise, kept apart from the pool's draws.
	uint32_t LeaderSeed(uint32_t directorSeed, uint32_t index);
}

#endif
