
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
		// true makes a hero's touch of an obelisk wait until the hero has walked into its ability's range
		// (Server::HoldInteraction). false answers it at once from any distance, as before 2026-11-30.
		CONFIG_INTERACT_REACH,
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
		// true has the server walk each player's hero between that player's commands, as its client walks
		// it: from each command's stamp along the level's navmesh at the hero's live speed (docs/sync.md,
		// hero walks). Only simulated, never sent to the hero's own client. Trigger volumes, pads, orbs,
		// the exit circle, ability ranges and the AI then see the hero where it is, not where its last
		// command was sent from. false holds the hero on its last command's stamp, as before. On by default:
		// with it on the whole self-check gives the same verdicts as with it off.
		CONFIG_HERO_WALK,
		// true (with HERO_WALK) has the server walk a hero after the target of a request its client pursues:
		// one the client finds out of reach itself (0x4d5a90 result 3 -> 0xa149c0, stop at both footprints
		// plus 0.9 x the ranked range), or one it found in reach that the server answered "pursue" (reply 8,
		// 0x4d64d0 case 8: stop at both footprints plus the range), until the retry the client sends on
		// arrival. false holds a pursuing hero at its request's stamp, as before.
		CONFIG_HERO_PURSUIT_WALK,
		// true plans the walks the server gives a player's hero (a charge's MoveToObject or MoveToCircleEdge,
		// a fear's MoveToPointExact) along the level's navmesh on the hero's layer, and puts the landing of a
		// hero's slide or knockback (SlideToPoint, JumpInDirection) on the mesh as the client's jump start does
		// (0xa15240). false keeps the straight lines through walls, as before.
		CONFIG_HERO_MESH_MOVES,
		// true refuses a player's own command stamp that its DRIFT check flags too fast or off the mesh: the
		// hero is not put there, and ObjectTeleport snaps the client's hero back to where the server has it
		// (which raises its input-sync stamp, so the commands already on their way are stale). INFERRED that
		// the original enforced anything; false (the default) only logs the flag.
		CONFIG_HERO_POSITION_ENFORCE,
		// true answers nGameObject.GetLinearVelocity for a player's hero with its walk's velocity (heading
		// times the speed it walks at now), which TargetUtils' leadTarget aims ahead with; false (and for
		// anything else) gives 0, 0, 0 as before.
		CONFIG_HERO_VELOCITY,
		// true stops an NPC's walk a footprint short of a closed horde door (the doors are not in the navmesh).
		// INFERRED: that a closed door held NPCs on the native server at all (the server walks NPCs itself;
		// only the client's physics is known to have the doors), and the door's shape (see HERO_WALK's doors in
		// docs/sync.md). The NAV line shows cut=1 when it cut a walk. false walks NPCs through closed doors on
		// the server, as before.
		CONFIG_NPC_DOOR_CUT,
		// true keeps a walk the server gives a player's hero going as its client's mover does: one after a
		// target object (a charge's MoveToObject) is planned again toward where the target is now, and one
		// toward a point is clamped to 15 m and planned again every 250 ms (0x9e8700, 0x9e82c0; the interval
		// INFERRED). false plans it once, as before (a charge ends where its target stood when it started).
		CONFIG_HERO_MOVE_REPLAN,
		// true (with HERO_WALK) walks a player's hero in a straight line on a level with no loaded navmesh;
		// false (the default) holds it on its command stamps there, as before HERO_WALK (a straight walk could
		// cross walls onto pads, gates and trigger volumes). Every campaign level has a navmesh, so this only
		// matters when one fails to load, and for the self-checks' open ground, which set it.
		CONFIG_HERO_WALK_WITHOUT_MESH,
		// true (docs/campaign.md): after a won level the next chain level is prepared, the vote shows it in
		// the client's layout with the chain cap (game/chainvote.h), and Continue loads it in the same game. false:
		// both votes are the bytes Phylum always sent (cap 0 after a win, so the client forces Cash Out), the
		// vote after a win counts 30 s with no resend and nothing at 0, and each level's leader is the
		// encounter's own roll, as before. Off by default (a decision of 2026-11-29): the campaign self-checks
		// pass, but the vote after a win in the client's layout has never reached a client, and every 1-1
		// finish goes through it; <config key="CHAIN_CONTINUE" value="true" /> turns it on (PLAN.md,
		// overnight work: the play-test order).
		CONFIG_CHAIN_CONTINUE,
		// true: the vote's chain cap is 5, which the client reads as unlimited, whenever Continue is allowed.
		// false: the account's unlock_fuel_tanks capped at 5, the Ship Engine Upgrade rule (0x52971a; INFERRED that
		// the original sent unlock_fuel_tanks there). An account with 1 must cash out after every level. A
		// deliberate deviation until chain_progression is raised at Cash Out (PLAN stage 5).
		CONFIG_CHAIN_UNLIMITED,
		// false refuses Continue from 24 to 25 and 48 to 49: chaining to the next difficulty needs the Warp
		// Drive Upgrade (SporeLabsChainLevelSelect 0x0af8dee8), which no account has (INFERRED), so a chain run
		// ends at 6-4. true allows it.
		CONFIG_CHAIN_ACROSS_TIERS,
		// true: the vote after a won level cashes out when its countdown ends ("Time until automatic Reward",
		// SporeLabsChainLevelSelect 0x092f6a8b; INFERRED that the original did). false: nothing happens at 0.
		// Only with CHAIN_CONTINUE on.
		CONFIG_CHAIN_VOTE_TIMEOUT,
		// The countdown of the vote after a won level, in seconds. INFERRED from ChainLevels' unkFloat 150. The
		// vote before a run keeps 30 s, as always (INFERRED). Only with CHAIN_CONTINUE on (else 30 s).
		CONFIG_CHAIN_VOTE_SECONDS,
		// true: the vote before a run deploys the selected squad when its countdown ends ("DEPLOYMENT IN:",
		// PlanetScreen 0x0b5cf1c7; INFERRED), and the server resends its countdown (2 s in, then every 30 s).
		// The real client waits at that vote in the Spaceship state. false (the default): one countdown packet
		// and nothing at 0, as before.
		CONFIG_CHAIN_DEPLOY_TIMEOUT,
		// The client package that holds the loot records (LootRigblock, LootSuffix, LootPrefix). Opened
		// read only, once at server start; relative paths go through the data link, so the default finds
		// Darkspore/Data from DarksporeBin/Server and from any folder whose data links there.
		CONFIG_LOOT_PACKAGE_PATH,
		// true builds the cash-out from the game's rules (docs/loot.md): one item per planet completed
		// from the client's loot roll, Special/Rarified/Purified by the chances the game's LootRules.lua
		// gives for the chain's medals. false sends the old placeholders: four random parts, DNA 50, no
		// XP, this level's medals.
		CONFIG_LOOT_REWARDS,
		// true credits what a Cash Out hands over (DNA, XP and the cash-out's parts) to the account when
		// the web API next answers exitGame, getAccount, getPartList or logout, and saves the account;
		// before the first such save, the account file is copied once to <file>.pre-loot (never
		// overwritten). false shows the rewards only. Needs LOOT_REWARDS.
		CONFIG_SAVE_REWARDS,
		// true drops in-level loot by the client's death drop (0x9ce140, docs/loot.md): item containers
		// by rarity and DNA objects, which a hero picks up by walking over them; picked-up items reach the
		// account at the Cash Out. false: no item or DNA objects, a kill's DNA is collected at the kill.
		// On by default since 2026-12-01 (the user asked for enemy loot before the play test); what the
		// client shows of it (the containers, the pickup) has not been seen in play.
		CONFIG_LOOT_DROPS,
		// true (docs/campaign.md, "When a game goes"): a game whose last player left (Blaze removePlayer, a
		// logout, a new login of that player) is removed once its client has disconnected (or 10 s on, a
		// Phylum choice), and on its own never while a vote countdown could still hand rewards over: its
		// RakNet server and thread stop and the game port is free for the next mission. A new mission
		// (ResetDedicatedServer, finalizeGameCreation) first removes every game with no player, and a
		// joinGame of such a game removes it and finds none; these do not wait for a countdown, whose client
		// then cashes out as the game stops, as at the countdown's end. The Instance forgets a leaving player
		// on its own thread. false: as before, removePlayer only clears the user's game (the Instance forgets
		// the player on the Blaze thread), the Instance runs on holding the port, a joinGame finds it, logout
		// and login touch no game, and dead games stay in the list until the server stops. The next mission
		// then joins the stale game only with GAME_START_CHECK off too; with it on, that mission's creation
		// fails loudly (its port is taken). Both false is the old behaviour exactly.
		CONFIG_GAME_REMOVE_WHEN_EMPTY,
		// true: a game whose RakNet server cannot open its port (RakPeer::Startup fails: the port is taken,
		// or a socket error) says so in the log, naming the port and any game of ours holding it, and its
		// creation fails: finalizeGameCreation gets an error (INFERRED: the client then shows "Unable to start
		// planet") and the game is removed. false: as before, the failure is silent and the client connects to
		// whatever holds the port.
		CONFIG_GAME_START_CHECK,
		// true (the default): a won level raises the account's chain_progression, the MapRoom's "highest
		// level cleared" (it offers min(chain_progression + 1, 72), 0x5177ac): the Cash Out's grant carries
		// the highest chain index the run won, and the commit that adds its DNA and parts sets
		// chain_progression = max(old, that index), at most 72, never lower, even when the grant has no DNA,
		// XP or parts. A lost run (Game Over) keeps the levels it won (INFERRED, docs/loot.md): a grant with
		// only that progression is posted then. INFERRED when: the client does not show whether the original
		// raised it at LevelComplete or at the Cash Out. Needs SAVE_REWARDS (and LOOT_REWARDS). false: as
		// before, no grant carries a progression and chain_progression is never raised.
		CONFIG_SAVE_PROGRESSION,
		// true (the default): the vote before a run is the started level's own whatever CHAIN_CONTINUE: its
		// preload of the leader and planet agent (0x29) is the level's prepared one, and the level spawns that
		// leader; its VO (0x45) is the level's ChainLevels unk5, 0 when it has none (the client then plays
		// none, 0x448fc0). For 1-1 only 0x45 changes (base4's vo_ship_flow_reinfect_zelems is 2-3's line).
		// The client asks for 0x45's VO only when the player's progress is the vote's 0x04 - 1 (0x448fd9;
		// INFERRED that player+0x125c is the progression): at both 1-1 votes only at progress 0, so once
		// 1-1 is won no 1-1 vote plays it, whatever this key.
		// false: with CHAIN_CONTINUE off the 1-1 constants at 0x29 (ZelemSpecialHaster_Captain,
		// NomadSpacetimeAgent), the encounter's own leader roll and reinfect_zelems at 0x45 for every level,
		// as before; with it on the 0x29 preload and the leader as before, 0x45 reinfect_zelems.
		CONFIG_PRE_RUN_VOTE_FROM_LEVEL,
		// true (the default) picks a level's variant markersets (one of each group but "none": obelisks,
		// smart objects, spike sets, hordes) as the client picks them, from the seed and mask the server sends
		// it in GamePrepareForStart (0x9d6340, game/markersetroll.h), so the obelisks, machines, spawn points
		// and hordes the server places are those of the scenery the client draws. 1-1 then always gets
		// Smart_Objects_2, Obelisk_2, AI_SpikeB2c and Ai_Horde_1. false rolls them on the director's own
		// stream as before (the client may draw another variant; 1-1 has no horde in 5 runs of 9), and
		// LEVEL_DESTRUCTIBLES then makes only the machines of group "none" (1-1: the design set's 6), as the
		// server cannot tell which variants the client drew. DIRECTOR_FORCE_MARKERSETS still overrides
		// either roll for the server's own objects (not the destructibles). docs/level-objects.md.
		CONFIG_MARKERSET_CLIENT_ROLL,
		// true (the default) creates the level's destructibles (markers whose noun is a DestructibleOrnament:
		// 1-1's Gravitic Regulators and Stabilizers beside the island plates) from every markerset the client
		// loads (Instance::ClientDrawnMarkersets: the client's roll, or group "none" alone with
		// MARKERSET_CLIENT_ROLL off), as networked objects at level start, which the client never builds itself
		// (0x9d3720 leaves that noun type to the server). They only stand there: no collision, no AI, no
		// passive, no damage (docs/level-objects.md). false creates none, as before.
		CONFIG_LEVEL_DESTRUCTIBLES,
		// true gives the level's destructible machines their health, so they can be hit and broken
		// (docs/level-objects.md "Breaking them"). false leaves them standing as scenery nothing can hit, as
		// before 2026-11-30.
		CONFIG_LEVEL_BREAKABLES,
		// true runs overdrive: the meter fills by kills, the HUD's button starts it, it runs out (game/overdrive.h).
		// false leaves the meter empty and unlocked and ignores the button, as before 2026-11-30.
		CONFIG_OVERDRIVE,
		// true opens overdrive from the start for every account, for testing it before 2-1 is beaten.
		CONFIG_OVERDRIVE_UNLOCKED,
		// true locks the catalysts until 1-3's tutorial unlocks them (for an account that has not beaten 1-3),
		// drops that tutorial's crystals, and gives a player the account's number of catalyst slots. false:
		// never locked, nothing dropped by the tutorial, all nine slots, as before 2026-11-30.
		CONFIG_CATALYST_GATE,
		// true sends a death animation that cannot interrupt another animation again for 2.1 s, so that a
		// creature killed in the middle of its attack falls once that animation is over (game/animstates.h).
		// It needs data/serverdata/animstate/states.tsv (scripts/animstate_extract.py); without it, and with
		// false, a death is sent once, as before 2026-12-01.
		CONFIG_DEATH_ANIMATION_RESEND,
		// true (the default; needs MARKERSET_CLIENT_ROLL to place the server's own horde where the client draws it)
		// sends each level the first variant seed, of FNV-1 of "<level>_ai_1.Markerset", "_ai_2" and so on, whose
		// variant roll draws a markerset with a horde trigger, so every campaign level has its horde (doors,
		// gates and waves) on every run. The first is the seed sent before, so 1-1 keeps its Ai_Horde_1 and
		// every other pick; 11 of the 23 levels after it drew an empty horde variant with it and so never had
		// one. The original may have rolled a horde-less variant on some runs (INFERRED: its seed is not known);
		// false sends the first seed whatever it draws, as before 2026-12-01 (docs/level-objects.md).
		CONFIG_HORDE_EVERY_LEVEL,
		// true (the default) runs the level's tunnels (TunnelTeleporter, 1-3 and six later levels): a hero who walks
		// into a tunnel's trigger box gets the game's own TunnelTeleporterModifier, which walks it in, teleports it to
		// the tunnel's other end and walks it out. The client's callback (0xa1c820) does nothing in client mode
		// (0x9bcf80), so the server has to; before 2026-12-01 nothing happened at a tunnel. false: as before.
		CONFIG_LEVEL_TUNNELS,
		// The script functions bound on 2026-12-01 (docs/abilities.md "Functions the later levels and heroes
		// call"). False takes them away again: the scripts that call them fail or get nothing, as before.
		CONFIG_LATE_SCRIPT_FUNCTIONS,
		// true: an object with a gravity force (nGameObject.SetGravityForce: the Zelem boss's gravity orb, the
		// Scaldron sinkhole) drags the enemy heroes inside its radius toward it (docs/abilities.md "The gravity
		// pull"). INFERRED, all of it: the client only stores the numbers. false (the default until it is seen
		// in play): the force is kept and nothing moves.
		CONFIG_GRAVITY_PULL,
		// true (the default; needs SAVE_PROGRESSION): a player who leaves a game (removePlayer, a logout, a new
		// login) after winning levels of its run, with no Cash Out handed over and not at the vote after a win,
		// keeps those levels, as a Game Over keeps them: at the leave (GameManager::RemovePlayer, before the
		// logout's commit) that player gets a grant with only that chain_progression; the run's DNA, XP and
		// items are lost, as before. The case: 1-1 won, Continue, 1-2 quit from the menu (play test 2 of
		// 2026-11-29). At the vote after a win the Cash Out (the client's, or the countdown's at a left game's
		// close) carries the progression instead; a quit there without one still loses it. INFERRED: the client
		// does not say what the original kept at a quit. false: as before, only a Game Over keeps them, and a
		// quit after a Continue loses them.
		CONFIG_SAVE_PROGRESSION_AT_LEAVE,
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
