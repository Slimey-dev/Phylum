
#ifndef _GAME_CONFIG_HEADER
#define _GAME_CONFIG_HEADER

// Include
#include <array>
#include <cstdint>
#include <string>

// Game
namespace Game {
	// Config
	enum ConfigKey {
		CONFIG_SKIP_LAUNCHER = 0,
		CONFIG_VERSION_LOCKED,
		CONFIG_SINGLEPLAYER_ONLY,
		CONFIG_SERVER_HOST,
		CONFIG_SERVER_REDIRECTOR_PORT,
		CONFIG_SERVER_BLAZE_PORT,
		CONFIG_SERVER_PSS_PORT,
		CONFIG_SERVER_TICK_PORT,
		CONFIG_SERVER_TELEMETRY_PORT,
		CONFIG_SERVER_QOS_PORT,
		CONFIG_SERVER_HTTP_PORT,
		CONFIG_SERVER_HTTP_TELEMETRY_PORT,
		CONFIG_SERVER_HTTP_QOS_PORT,
		CONFIG_STORAGE_PATH,
		CONFIG_WWW_STATIC_PATH,
		CONFIG_DARKSPORE_INDEX_PAGE_PATH,
		CONFIG_TEMPLATE_CREATURE_PATH,
		CONFIG_TEMPLATE_CREATURE_PARTS_PATH,
		CONFIG_TEST_MOB_HEALTH,
		// true gives enemies the level's health and damage scaling (NpcScaling, docs/damage.md). false
		// leaves them their bare class values.
		CONFIG_ENEMY_SCALING,
		// 1 lets casts cost no mana, until orbs refill it as in the game
		CONFIG_TEST_FREE_MANA,
		// How many of the level's enemies to put around the hero's spawn point, for testing. 0 puts none.
		CONFIG_TEST_ENEMIES_AT_SPAWN,
		// true lets mobs run their AI gambits too. Off, only hero summons (pets, turrets) do, and mobs
		// keep the first-aggro cast they had before.
		CONFIG_AI_MOBS,
		// true lets the AI director spawn the level's enemies from its wander and spike points
		// (docs/director.md). false spawns none, apart from TEST_ENEMIES_AT_SPAWN.
		CONFIG_DIRECTOR_SPAWNS,
		// true runs the level's objectives from the game's scripts and sends them to the client
		// (ObjectivesInitForLevel, ObjectiveUpdated, ObjectivesComplete, the HUD clock in GameState),
		// and touching an obelisk runs its own ability. false sends no objective at all
		// (docs/objectives.md).
		CONFIG_LEVEL_OBJECTIVES,
		// true ends the level from the game's rules: once the boss is dead the client's RETURN TO SHIP
		// button beams the hero out (BeamOutModifier), LevelComplete sends ChainGame 0 to the chain vote,
		// and the cash-out screen gets its data. The level's exit (LevelExitPoint) stays shut unless
		// EXIT_CIRCLE is on. false keeps the old stand-in: RETURN TO SHIP shows the vote screen with
		// fixed medals. Either way the boss must die first: with DIRECTOR_ENCOUNTERS off nothing kills
		// it, so only TEST_EXIT_OPEN (which needs this on) lets the level end.
		CONFIG_LEVEL_END,
		// true makes a dead squad lose the level (ChainGame 1, the Game Over panel), refuses swaps the
		// client refuses, and swaps in a living hero when a dead one's player picks none.
		CONFIG_SQUAD_DEATH,
		// true counts the boss as dead from the level's start, so RETURN TO SHIP is offered at once (and,
		// with EXIT_CIRCLE on, the exit's beam-out circle is there: 1-1, by the boss arena), for testing
		// the level's end before the boss is built.
		CONFIG_TEST_EXIT_OPEN,
		// true opens the level's exit when the boss dies: the engine answers LevelExitPoint's BossDead
		// condition from the director's boss flag, and the exit casts BeamOut, whose script puts the
		// beam-out circle (warp_out_circle) down and takes the heroes standing in it out. false (the
		// default) leaves the shipped Condition_BossDead.lua, which always answers false, so the exit
		// never opens and RETURN TO SHIP is the only way out, as in the 16 campaign levels that have no
		// LevelExitPoint. INFERRED that the original never opened it: the shipped condition is a
		// constant false and Darkspore.exe evaluates conditions only through their Lua (0xa33170, one
		// dispatch entry at 0x102a2f4); but the binary does register nGameDirector.IsBossDead (0xa05850),
		// which no shipped script calls, so a live server's script may have differed.
		CONFIG_EXIT_CIRCLE,
		// true runs the level's hordes and its boss fight (docs/director.md): the horde triggers, their
		// doors (networked objects the client is sent at level start), gate teleporters and waves, and
		// the boss arena's waves and leader. false leaves them out; the rest of the director still runs,
		// but no boss dies, so the level cannot end unless TEST_EXIT_OPEN is on.
		CONFIG_DIRECTOR_ENCOUNTERS,
		// true sends DirectorState (0x8B) whenever the hordes or the boss change it, which drives the
		// client's horde and boss HUD and its beam-out button. false sends it only at the level start,
		// apart from the boss's death (boss complete and the boss id), without which the client never
		// offers RETURN TO SHIP.
		CONFIG_DIRECTOR_STATE,
		// Markersets to take instead of the director's roll for their variant group, separated by
		// commas, for testing ("zelems_1_Ai_Horde_1.Markerset"). Empty rolls every group.
		CONFIG_DIRECTOR_FORCE_MARKERSETS,
		// true starts a player with the abilities the level's tutorial has not unlocked yet locked
		// (LabsPlayer field 21): 1-1 unbeaten starts with three, and its zone and boss scripts unlock
		// the rest (docs/director.md, ability unlocks). The start counts are INFERRED. It needs
		// DIRECTOR_ENCOUNTERS, which makes the level's trigger zones. false sends everything unlocked.
		CONFIG_ABILITY_UNLOCKS,
		// true drops health, mana and resurrect orbs by the client's rule (0x9ce140) when an enemy dies
		// or an obelisk is touched, and picks up health and mana orbs (docs/orbs.md); false keeps the old
		// single health orb and no pickups.
		CONFIG_ORB_DROPS,
		// The seed of utils::random, which rolls crits, damage, catalysts and the like. Empty or 0 takes
		// a new one at each start; the server prints it, so a run's rolls can be played again.
		CONFIG_RANDOM_SEED,
		CONFIG_END
	};

	class Config {
		public:
			static std::string RecapVersion();

			static void Load(const std::string& path);

			static const std::string& Get(ConfigKey key);
			static bool GetBool(ConfigKey key);
			static int16_t GetI16(ConfigKey key);
			static int32_t GetI32(ConfigKey key);
			static int64_t GetI64(ConfigKey key);
			static uint16_t GetU16(ConfigKey key);
			static uint32_t GetU32(ConfigKey key);
			static uint64_t GetU64(ConfigKey key);
			static void Set(ConfigKey key, const std::string& value);

		private:
			static void GenerateDefault(const std::string& path);
		
		private:
			static std::array<std::string, CONFIG_END> mConfig;
	};
}

#endif
