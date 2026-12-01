
#ifndef _GAME_INSTANCE_HEADER
#define _GAME_INSTANCE_HEADER

// Include
#include "animstates.h"
#include "predefined.h"

#include "blaze/types.h"
#include "blaze/functions.h"

#include "raknet/types.h"

#include "player.h"
#include "level.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <functional>
#include <mutex>
#include <optional>

#include "animationtrace.h"
#include "cashout.h"
#include "castpursuit.h"
#include "heroaction.h"
#include "director.h"
#include "directorspawner.h"
#include "deathrules.h"
#include "navigation.h"
#include "killtally.h"
#include "orbdrops.h"
#include "triggeroccupancy.h"
#include "levelclock.h"
#include "levelend.h"
#include "objectivepackets.h"
#include "recentdamage.h"
#include "rewardledger.h"
#include "squadstate.h"
#include "preparedlevel.h"

// Game
namespace Game {
	// GameInfo
	struct GameInfo {
		std::map<std::string, std::string> attributes;

		std::vector<uint32_t> capacity;
		std::vector<uint32_t> slots { 0 };

		std::string name;
		std::string level;
		std::string type;

		uint64_t settings = 0;

		int64_t clientId = 0;

		Blaze::IpAddress internalIP;
		Blaze::IpAddress externalIP;

		Blaze::PresenceMode presenceMode;
		Blaze::GameState state;
		Blaze::GameNetworkTopology networkTopology;
		Blaze::VoipTopology voipTopology;

		uint16_t maxPlayers = 0;
		uint16_t queueCapacity = 0;

		bool resetable = false;
		bool ignore = false;
	};

	using GameInfoPtr = std::shared_ptr<GameInfo>;

	// Rule
	struct Rule {
		std::string name;
		std::string thld;
		std::string value;
	};

	// Criteria
	struct Criteria {
		// Custom
		uint32_t ida;
		// NAT
		// PSR
		// RANK
		std::vector<Rule> rules;

	};

	// Matchmaking
	struct Matchmaking {
		GameInfoPtr gameInfo;
		std::string id;
	};

	// CashOutData
	// The cash-out block (game/cashout.h), written whole.
	class CashOutData : public CashOutBlock {
		public:
			void WriteTo(RakNet::BitStream& stream) const;
	};

	// Predefined
	class ObjectManager;
	class Lua;
	class ModifierSystem;
	class ScriptTriggerVolumes;
	class JumpArc;
	struct ModifierInstance;
	class DamageEvents;
	class ActionEvents;
	class AbilityEvent;
	class Ability;
	class AbilityEventDelivery;
	struct DamageReport;
	class LevelObjectives;
	class LevelExit;
	class LevelEncounters;
	class LevelDestructibles;
	class HeroWalker;
	class HeroPositionCheck;
	struct DirectorStateFields;

	// Instance
	class Instance {
		private:
			static InstancePtr Create(uint32_t id);

			Instance(uint32_t id);

		public:
			~Instance();

			bool Start();

			// Objects and scripts with no network, which is all a check needs.
			void CreateWorld();
			void StartOffline(const SporeNet::UserPtr& user, std::function<void(std::string_view)> observer);
			// For the checks, with StartOffline: each packet's bytes after its id, as the client reads them.
			void ObservePacketBytes(std::function<void(uint8_t packetId, const std::vector<uint8_t>& bytes)> observer);
			// For the checks, with StartOffline: each packet with whether it would go reliably (Server::Send).
			void ObservePacketReliability(std::function<void(uint8_t packetId, const std::vector<uint8_t>& bytes, bool reliable)> observer);
			// For the checks: a player's action command from the offline client (StartOffline), for this
			// hero, as OnActionCommandMsgs handles it. A request (7, 8) casts abilityId, which the server
			// would take from the player's deck.
			void DriveActionCommand(const ObjectPtr& hero, const RakNet::ActionCommandData& command, uint32_t abilityId);
			// For the checks: what the server loop does for held requests after each update.
			void UpdateHeldRequests();
			void Stop();
			// Its last player left (GameManager, docs/campaign.md "When a game goes"): the server goes on until
			// its client is done (Server::UpdateClose). False when there is no server to wait on (none made, or
			// it never opened its port): the caller removes the game at once. An offline check server counts.
			bool RequestClose(uint64_t nowMs);
			// Whether the game's RakNet socket is open and its loop runs (from any thread).
			bool IsServing() const;
			// RemovePlayer from the Blaze/HTTP thread (GameManager with GAME_REMOVE_WHEN_EMPTY on): while the
			// game's thread runs (it walks mPlayers every turn) the erase goes to it as a task; with no thread
			// (none started, an offline check) it is done here.
			void RemovePlayerOnItsThread(int64_t id);
			// SAVE_PROGRESSION_AT_LEAVE (with SAVE_PROGRESSION), from GameManager's leave (removePlayer, a logout,
			// a new login), on the Blaze/HTTP thread before the Instance forgets the player: a player who won a
			// level of this run, got no hand-over and is not at the vote after a win (where its Cash Out, or the
			// countdown's, may still come and carries it) gets a grant with only that progression, as
			// KeepProgressionOfLostRun gives it (INFERRED that a quit keeps it). Posted before the call returns,
			// so the logout's commit that follows a removePlayer saves it. While the game's thread runs, what a
			// leave keeps is read from RefreshProgressionAtLeave's copy; with none (an offline check) from the
			// ledger. At most once per player and progression. Gives how many were posted (0 or 1).
			size_t KeepProgressionAtLeave(int64_t id);
			// SAVE_PROGRESSION_AT_LEAVE: on the game's thread, every turn of its loop: the copy of what a leave
			// of each player would keep now, for KeepProgressionAtLeave on the Blaze/HTTP thread.
			void RefreshProgressionAtLeave();
			// The UDP port the game's server opens: the client's own, from ResetDedicatedServer's HNET.
			uint16_t GetPort() const { return mData.hostNetwork.exip.port; }
			// For the checks: Stop has run (no server, no level systems).
			bool IsStoppedForCheck() const { return !mServer && !mLua; }
			// The world without the server (CreateWorld's and Stop's level part): objects, Lua, modifiers,
			// triggers, objectives, exit, encounters. A chain move tears it down and makes it again.
			void CreateLevelSystems();
			void TearDownLevelSystems();

			// Continue at the vote (docs/campaign.md): CHAIN_CONTINUE on, the level won, the next one
			// prepared and the vote's cap letting the client continue.
			bool CanContinue() const;
			// The chain move: everything of the level just won goes (no packet: the client unloaded it
			// itself, 0x4e6670), the prepared level is committed in a new world, and the level starts again
			// as a first level does once the client is in (OnPlayerStart). Needs the server, never starts it.
			bool BeginNextLevel();
			// How many levels this game has played (1 for the first).
			uint32_t GetLevelCount() const { return mLevelCount; }

			bool IsLevelLoaded() const;
			// The chain level of the chain data's index, prepared on the instance's director stream and
			// committed (game/instancecampaign.cpp), once.
			bool LoadLevel();
			// A chain level read into all its start needs, its pool drawn on `stream` (docs/campaign.md).
			// Touches nothing of the running level.
			std::optional<PreparedLevel> PrepareLevel(uint32_t index, bool firstVisit, DirectorRandom& stream, uint32_t streamSeed) const;
			// Makes a prepared level the instance's: its Level, navmesh, spawn points, pool, leader, and (for
			// a next level) its director stream.
			void CommitLevel(PreparedLevel&& prepared);
			// With CHAIN_CONTINUE on, at LevelComplete: the next chain level, on its own stream, and the vote's
			// next-level fields and chain cap from it.
			void PrepareNextLevel();
			const std::optional<PreparedLevel>& GetNextLevel() const { return mNextLevel; }
			// The leader the level's final fight spawns (the one the vote preloaded), 0 for none.
			uint32_t GetPreparedLeader() const { return mPreparedLeader; }
			// The client's first-visit rule (0x9fc445) over the players in the game.
			bool IsFirstVisit(uint32_t index) const;
			std::vector<uint32_t> GetPlayerProgressions() const;
			// For the checks (docs/campaign.md's per-level table).
			const Level& GetLevelForCheck() const { return mLevel; }
			const DirectorSpawner& GetDirectorSpawnerForCheck() const { return mDirectorSpawner; }
			size_t GetPlayerSpawnpointCountForCheck() const { return mPlayerSpawnpoints.size(); }
			// The Lua's trace file, gap log and trace observer, kept here and given to every Lua this
			// instance makes (CreateWorld), so a Lua made for a later level traces where the first did.
			void SetLuaTrace(const std::string& tracePath, const std::string& gapPath, std::function<void(const std::string&)> observer);
			// For the checks: the director stream, to copy and compare draws without using any.
			const DefaultDirectorRandom& GetDirectorRandomForCheck() const { return mDirectorRandom; }
			// The level's navmesh, which NPC walks and the nLocomotion queries plan on (docs/sync.md);
			// nullptr when the level has none (NPCs then walk straight lines). SetNavMesh replaces it,
			// for a self-check on a real level's mesh.
			const NavMesh* GetNavMesh() const;
			void SetNavMesh(std::shared_ptr<const NavMesh> mesh);
			// The level's DirectorClass entries with their nouns and challenge values looked up. An
			// entry whose noun the server does not have is left out.
			std::vector<DirectorClassEntry> GetDirectorEntries(const std::vector<DirectorClass>& classes) const;
			// The director's spawn points: wander points and spike sets from the level's AI markersets,
			// one markerset per variant group.
			void BuildDirectorSpawner();
			// Spawns what the director's points give for where the heroes are now.
			void UpdateDirector();
			// The hordes and the boss fight (LevelEncounters), every tick while DIRECTOR_ENCOUNTERS is on,
			// then any DirectorState change to the clients.
			void UpdateEncounters();
			LevelEncounters* GetEncounters();
			// The level's destructibles (LEVEL_DESTRUCTIBLES, docs/level-objects.md), made at the first
			// player's start.
			LevelDestructibles* GetDestructibles() { return mDestructibles.get(); }
			// DirectorState as the clients should have it now (all zero at the level's start).
			const DirectorStateFields& GetDirectorState() const;
			// The level's boss fight is over: its leader is dead and its waves are gone (LevelEncounters,
			// once). The boss is then dead (OnBossDead): DirectorState's mbBossComplete makes the client
			// offer RETURN TO SHIP, which ends the level (with EXIT_CIRCLE on, LevelExitPoint's BeamOut
			// also opens). A boss a script named that still lives (SetBossId) ends it instead.
			void OnBossDefeated(uint32_t bossId);
			// TEST_ENEMIES_AT_SPAWN: the level's special enemies around the player's spawn point, for testing.
			void SpawnTestEnemies(const PlayerPtr& player);
			// One markerset of each variant group, picked by weight as the client's 0x9d6340 does, and
			// every markerset of group "none". Once per game; the obelisks and the director use it.
			const std::vector<std::string>& ChooseMarkersets();
			// The markersets the client loads, as far as the server knows them (ClientDrawnMarkersets in
			// game/markersetroll.h): the client's roll with MARKERSET_CLIENT_ROLL, else group "none" only;
			// DIRECTOR_FORCE_MARKERSETS does not change it. The level's destructibles are made from these.
			const std::vector<std::string>& ClientDrawnMarkersets();

			MarkerPtr GetMarker(uint32_t id) const;

			PlayerPtr GetPlayer(int64_t id) const;
			PlayerPtr GetPlayerByIndex(uint8_t index) const;
			PlayerPtr AddPlayer(const SporeNet::UserPtr& user, uint8_t index);
			void RemovePlayer(int64_t id);

			uint32_t GetId() const;
			uint64_t GetTime() const;
			uint64_t GetTimeElapsed() const;

			ObjectManager& GetObjectManager();
			const ObjectManager& GetObjectManager() const;

			ModifierSystem& GetModifiers();
			ScriptTriggerVolumes* GetTriggerVolumes();

			// A hit that landed, for the scripts that react to damage.
			void ReportDamage(const DamageReport& hit);
			float GetRecentDamage(uint32_t victim, float cap, float seconds) const;
			void ReportDodge(uint32_t victim, uint32_t attacker);
			void ReportUsedAbility(uint32_t agent, uint32_t descriptors);
			// A cast is about to run: UsedAbility, then StartedNewAction for an ability that needs its agent.
			void ReportCastStarted(uint32_t agent, const Ability& ability);
			// An event a script sends (nAbility.SendAbilityEvent), to the agent's casts and modifiers.
			void SendAbilityEvent(uint32_t agent, const AbilityEvent& event);
			// What raises the action events (StartedNewAction, BreakRoot and the rest). Null outside a world.
			ActionEvents* GetActionEvents();

			// Starts the always-on modifier the object's class names, if it has one.
			// Not on a parked hero: only the deployed one has its passive (Soul Link borrows the
			// parked ones' passives, which only makes sense if they are off).
			void StartPassive(const ObjectPtr& object);
			void StopPassive(const ObjectPtr& object);

			Lua& GetLua();
			const Lua& GetLua() const;
			// Walks the players' heroes between their commands (HERO_WALK, docs/sync.md).
			HeroWalker& GetHeroWalker();
			// Judges the players' command stamps against the server's hero positions (DRIFT, docs/sync.md).
			HeroPositionCheck& GetHeroPositionCheck();

			auto& GetServer() { return *mServer; }
			const auto& GetServer() const { return *mServer; }

			// The campaign keys (docs/campaign.md) for this instance: the config's, unless a check set its own
			// (a per-instance value, so no cached key or other instance is touched).
			bool ChainContinueOn() const;
			bool ChainUnlimitedOn() const;
			bool ChainAcrossTiersOn() const;
			// The vote's countdown (CHAIN_VOTE_TIMEOUT, CHAIN_VOTE_SECONDS, CHAIN_DEPLOY_TIMEOUT); the vote
			// before a run lasts 30 s (a check may shorten it).
			bool ChainVoteTimeoutOn() const;
			float ChainVoteSeconds() const;
			bool ChainDeployTimeoutOn() const;
			float PreRunVoteSeconds() const;
			// SAVE_PROGRESSION, and only with SAVE_REWARDS and LOOT_REWARDS on (docs/loot.md): the Cash Out's
			// grant carries the run's highest won index, and a lost run posts one with only that.
			bool SaveProgressionOn() const;
			// SAVE_PROGRESSION_AT_LEAVE (the check's key first), and SAVE_PROGRESSION on.
			bool ProgressionAtLeaveOn() const;
			// PRE_RUN_VOTE_FROM_LEVEL (docs/campaign.md): the vote before a run preloads the level's own
			// leader and agent and sends its own VO, and the level spawns that leader, with CHAIN_CONTINUE off too.
			bool PreRunVoteFromLevelOn() const;
			// The leader preload and the encounter's leader follow the prepared level (either key above).
			bool UsesPreparedLeader() const { return ChainContinueOn() || PreRunVoteFromLevelOn(); }
			struct CampaignKeys {
				std::optional<bool> chainContinue;
				std::optional<bool> unlimited;
				std::optional<bool> acrossTiers;
				std::optional<bool> voteTimeout;
				std::optional<uint32_t> voteSeconds;
				std::optional<bool> deployTimeout;
				std::optional<uint32_t> preRunSeconds;
				std::optional<bool> saveProgression;
				std::optional<bool> preRunVoteFromLevel;
				std::optional<bool> progressionAtLeave;
			};
			void SetCampaignKeysForCheck(const CampaignKeys& keys) { mCampaignKeysForCheck = keys; }

			auto& GetChainData() { return mChainData; }
			const auto& GetChainData() const { return mChainData; }

			auto& GetStateData() { return mStateData; }
			const auto& GetStateData() const { return mStateData; }

			auto& GetCashOutData() { return mCashOutData; }
			const auto& GetCashOutData() const { return mCashOutData; }

			auto& GetInfo() { return mData; }
			const auto& GetInfo() const { return mData; }

			// The level's objectives (docs/objectives.md). Null outside a world.
			LevelObjectives* GetLevelObjectives() { return mLevelObjectives.get(); }
			// What a client arriving in the level gets in ObjectivesInitForLevel: empty while the
			// objectives are switched off or not started.
			std::vector<ObjectiveRecord> GetObjectiveRecords() const;
			// GameState's objective time: ms since the level started, frozen once it is complete.
			uint64_t GetObjectiveTimeMs() const;
			// The level starts with the first GameStart.
			void StartLevelClock();
			// Sends a script's ObjectiveUpdated to every client.
			void SendObjectiveUpdate(const ObjectiveUpdate& update);
			// Starts these objectives, by registered name, in this order (the level's choice, or a check's).
			void StartObjectives(const std::vector<std::string>& names);
			// The level's way out. Null outside a world.
			LevelExit* GetLevelExit() { return mLevelExit.get(); }

			// The director's spawns that count for kill percent (DefeatAllMonsters). Hordes and the
			// boss must not be added (the client leaves them out, 0x9fadc0).
			KillTally& GetKillTally() { return mKillTally; }
			const KillTally& GetKillTally() const { return mKillTally; }

			// The boss of the level. OnBossDefeated, its death once a script named it, or OnBossDead lets
			// the level end.
			BossState& GetBoss() { return mBoss; }
			const BossState& GetBoss() const { return mBoss; }
			// nGameDirector.SetBossId (boss scripts call it): the level ends when that object dies. Also
			// DirectorState's mBossId. A horde's leader is not set here: its fight ends in OnBossDefeated.
			void SetBossId(uint32_t id);
			// The boss died: the director's boss complete flag, which DirectorState takes to every client
			// on the next update (UpdateEncounters). With EXIT_CIRCLE on, the exit's BossDead condition
			// holds from now on. Once; later calls do nothing.
			void OnBossDead();

			// The boss alive and the level being played again, with no vote pending. The self-check plays
			// more than one level's end in one instance. The next level (stage 4) needs this too, and more:
			// the objectives, the clock and the heroes BeamOutModifier hid.
			void ResetLevelEnd();
			// nGameSimulator.LevelComplete (server-only in the original): once per level, the clock stops,
			// the objectives are scored and sent, and every client goes on to the chain vote.
			void CompleteLevel();
			const LevelEnd& GetLevelEnd() const { return mLevelEnd; }
			// The last hero death not yet answered by a resurrect orb (director+0x498, 0x9faf90).
			uint64_t GetLastHeroDeathMs() const { return mResurrectOrbs.GetLastDeathMs(); }
			// The resurrect orb rule's state (docs/orbs.md).
			ResurrectOrbGate& GetResurrectOrbGate() { return mResurrectOrbs; }
			// The draws of the orb drops; the checks script them. nullptr goes back to the director's.
			void SetOrbRandomForCheck(DirectorRandom* random) { mOrbRandom = random ? random : &mDirectorRandom; }
			// For the checks: false holds the orb drops off, as ORB_DROPS false does, so that checks
			// which are not about orbs run as before them.
			void SetOrbDropsForCheck(bool on) { mOrbDropsForCheck = on; }
			// For the checks: every dropped orb dropped ms earlier.
			void AgeOrbsForCheck(uint64_t ms);
			// Self-checks: a player's end-of-level kill count (PlanetData kills).
			uint32_t GetKillsForCheck(uint8_t player) const { return player < mLevelResults.size() ? mLevelResults[player].kills : 0; }

			// The loot track (docs/loot.md): what each player earned this chain, and the draws of the loot
			// rules (seeded from the time and the game id; the checks give a fixed seed).
			RewardLedger& GetRewardLedger() { return mRewardLedger; }
			const RewardLedger& GetRewardLedger() const { return mRewardLedger; }
			void SetLootRandomForCheck(std::unique_ptr<LootRandom> random);
			// The level's difficulty as the director and the loot rules take it (1 is 1-1).
			uint32_t GetDirectorDifficulty() const { return mDirectorDifficulty; }
			// LOOT_REWARDS: each player's chances from LootRules.lua for the chain's medals, and one item
			// per planet from the client's loot roll (docs/loot.md), again (the checks use it).
			void RefillLootRewardsForCheck() { FillLootRewards(); }
			// The squad wipe's end of the level (UpdateLevelEnd -> FailLevel: Game Over, the ledger cleared),
			// for the checks, which do not kill a whole squad.
			void FailLevelForCheck() { FailLevel(); }
			// LOOT_REWARDS: a death's DNA by the client's rule (0x9cabf0), into the ledger of the player
			// the kill counts for (docs/loot.md). The amount, or 0.
			int32_t CreditKillDna(const ObjectPtr& victim, uint32_t killerId);
			// The player chose Cash Out (ChainPlayerMsgs subtype 2): what it earned this chain goes to its
			// account's mailbox once (the web API commits it, docs/loot.md). Gives whether anything went.
			bool HandOverRewards(const PlayerPtr& player);
			// SAVE_PROGRESSION, at a lost run (FailLevel, before the ledger goes): each player who won a level
			// of this chain gets a grant with only that progression (INFERRED that a loss keeps it). Gives how
			// many were posted.
			size_t KeepProgressionOfLostRun();
			// LOOT_DROPS: a death's in-level drop (0x9ce140's DNA and loot branches): a DNA object carrying
			// the rule's amount, and item containers by the death drop rule. Gives the objects made.
			// The checks give a difficulty (0: the level's).
			std::vector<ObjectPtr> DropDeathLoot(const ObjectPtr& victim, uint32_t killerId, uint32_t difficultyForCheck = 0);
			// LOOT_DROPS: a living deployed hero within a DNA object's reach (DNA.Noun's trigger, sphere
			// radius 2, onStay DNA_Pickup, which the client leaves to the server) takes its DNA into its
			// player's ledger, with a dna_pickup event. Each update.
			void UpdateDnaPickups();
			// The gravity pull (GRAVITY_PULL, docs/abilities.md "The gravity pull"). An object whose gravity force
			// was set is remembered; each update, every living deployed hero of another team within the force's
			// radius of it (centre to centre) is given an external velocity of |forceForMover| toward it (away
			// for a positive number), sent again when its direction has turned by more than about 10 degrees,
			// and cleared when the hero is out of every radius, the force is 0 again or the object is gone.
			// INFERRED: the client holds no rule for it. Shots are not bent (the component's `force`).
			void OnGravityForceChanged(uint32_t objectId);
			void UpdateGravityPulls();
			size_t GetGravityPulledCount() const { return mGravityPulled.size(); }
			// One DNA drop taken by a hero now: nGameObject.DNAPickup (the game's DNA_Follow flies the DNA to a
			// hero and then calls it). The client's is empty (0xa03fa0 -> 0x9c98b0), so what the original
			// server did is INFERRED to be the pickup the server already makes when a hero stands on the DNA.
			// False when the object is no DNA drop still lying, or the other no player's hero.
			bool PickUpDna(uint32_t dnaId, uint32_t heroId);
			void GiveDna(const PlayerPtr& picker, const ObjectPtr& pickerHero, const ObjectPtr& dna, int32_t amount);
			// The in-level item a dropped container holds (LOOT_DROPS), or nothing.
			const LootItem* GetDroppedItem(uint32_t objectId) const;
			// Why the last cash-out did not come wholly from the game's rules; empty when it did.
			const std::string& GetCashOutFallback() const { return mCashOutFallback; }

			// A player's squad as the client judges it (living heroes, swap admission).
			SquadState GetSquadState(const PlayerPtr& player) const;
			// A swap the player asked for: refused where the client would refuse it (0x9c2b30).
			void RequestSwap(const PlayerPtr& player, uint32_t creatureIndex);
			// nGameObject.UndeployPlayerObject (0xa03b10): the hero leaves the world (beam-out).
			void UndeployHero(const ObjectPtr& object);
			// nPlayer.PickUpResurrectOrb (0xa082c0): each player's first dead hero comes back with a
			// share of its health. Answers whether any did.
			bool PickUpResurrectOrb(uint32_t orbId);

			void AddServerTask(std::function<void(void)> task);
			// An AddEvent task's turn on the game thread (Lua::FireEvent); nothing if its Lua is gone.
			void FireLuaEvent(uint64_t generation, uint32_t id);
			void AddClientTask(uint8_t id, RakNet::PacketID packet);

			// Events
			void OnObjectCreate(const ObjectPtr& object);
			void OnObjectDestroy(const ObjectPtr& object);
			// killerId: who dealt the killing blow, 0 when not known (a script's KillObject).
			// hit: the killing hit's HitDescriptors bits, when it was a hit (not KillObject).
			void OnObjectDeath(const ObjectPtr& object, bool critical, bool knockback, uint32_t killerId = 0,
				std::optional<uint32_t> hit = std::nullopt);
			// A dead object brought back (a Zelem repair, a resurrect orb): a counted spawn is alive again.
			void OnObjectRevived(const ObjectPtr& object);
			// An object that goes: what its death left kept by its id is forgotten, as ids are used again.
			void OnObjectRemoved(uint32_t id);
			// A dead NPC's casts that need their agent end (deathrules.h, EndsWithAgentDeath).
			void EndCastsAtDeath(const ObjectPtr& object);

			void OnPlayerStart(const PlayerPtr& player);
			// OnPlayerStart's end: the objectives, every object and the squad, sent to the player's client.
			void SendWorldTo(const PlayerPtr& player);
			// The self-check loads the scripts itself, without OnPlayerStart. While set, passives start as in a game.
			void SetScriptsReady(bool ready);

			uint32_t AddTask(uint32_t delay, std::function<void(uint32_t)> task);
			void CancelTask(uint32_t id);

			// Network safe functions
			bool ServerUpdate() const;
			bool Update();

			// A player's own walk (the client already moves its hero), or a move the server gives,
			// such as a script's charge, which the client must be told to make. An NPC's walk is
			// followed on the server and streamed to the clients (docs/sync.md). cause names what
			// stopped or teleported it, for the trace.
			enum class MoveOrigin { Server, Player };
			void MoveObject(const ObjectPtr& object, const Locomotion& locomotionData, MoveOrigin origin = MoveOrigin::Server,
				std::string_view cause = {});
			// While an object's moves are held, MoveObject still updates the server's state for it
			// but sends the clients nothing. For a move that another replaces in the same tick: a
			// stop sent before a walk teleported the pet to the server's guess of where it was.
			void HoldMoves(uint32_t objectId);
			void ReleaseMoves(uint32_t objectId);
			// Every client plays the jump from these values (ObjectJump).
			// The packet's second vector is where the object faces during the jump (client 0xa15240
			// stores it at loco+0x1c4), not where it goes; the destination says that.
			void SendObjectJump(const ObjectPtr& object, const JumpArc& arc, const glm::vec3& facing, float speed, float minHeight, float maxHeight, float rangeToHitMaxHeight);

			// Abilities / Combat / Etc
			// The answer to a hero's cast: whether it runs, and the cooldown the reply shows.
			// An ability with no script costs nothing and shows unscriptedCooldownMs.
			// waits: refused only until the cast before it ends (its cooldown or its unpaid swing).
			// manual: the cooldown is paid later, at the script's PayCooldownAndMana (its hit).
			struct CastAnswer {
				bool allowed = false;
				uint32_t cooldownMs = 0;
				bool waits = false;
				bool manual = false;
			};
			CastAnswer PayForCast(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t unscriptedCooldownMs);

			// What PayForCast would allow now, without paying or tracing.
			bool IsCastReady(const ObjectPtr& object, uint32_t abilityId, int32_t rank) const;

			// Whether a hero's cast waits for the client to walk the hero into range (CastPursuit).
			// Asked before PayForCast: a waiting cast costs nothing. Gives the retry on arrival its target back.
			// sync, index: the request's sync byte and ability index, which the chase keeps for its retry.
			bool PursueBeforeCast(const ObjectPtr& object, RakNet::CombatData& combatData, uint8_t sync = 0, uint32_t index = 0);
			// The live chase of this hero whose retry carries this sync (CastPursuit::Find).
			std::optional<CastPursuit::Chase> FindChase(uint32_t objectId, uint8_t sync) const;
			// The client gave up its pursuit (0x4d64d0 case 1 for any request, case 2 for the chase's sync; a
			// move or a stop, 0x4e5b90's tail): so does the server. sync: only the chase with that sync.
			void ForgetChase(uint32_t objectId, std::optional<uint8_t> sync = std::nullopt);
			// The hero's own move or stop: its chase stays for a retry (CastPursuit::EndByMove).
			void EndChaseByMove(uint32_t objectId);

			// Trace lines for tools/ingame/probe.py: an object's footprint after its SPAWN line, and the
			// range and server gap (edge to edge) of a targeted cast as it is decided.
			void TraceFootprint(const ObjectPtr& object) const;
			void TraceReach(const ObjectPtr& caster, const ObjectPtr& target, uint32_t abilityId, float range) const;

			// nPlayer.DropCrystals (0xa0bb10, 1-3's tutorial job): one crystal for each player in the game,
			// dropped 1 to 3 m beyond the hero's edge, of the level's difficulty (2 at least). Gives those made.
			std::vector<ObjectPtr> DropTutorialCrystals(const PlayerPtr& player, ObjectPtr hero = nullptr);

			// A creature's death animation: sent, and sent again for a while when it is one that cannot
			// interrupt the animation before it (game/animstates.h, DEATH_ANIMATION_RESEND).
			void SendDeathAnimation(const ObjectPtr& object, uint32_t state);
			void UpdateDeathAnimations(uint64_t nowMs);
			size_t GetDeathResendCount() const { return mDeathResends.Count(); }
			// The breakable machines that still stand (Object::IsBreakable with health left).
			size_t CountBreakables() const;
			// The standing breakables the DestroyAllDestructables objective counts when they break: NPC type
			// Destructible with a marker id, as its script tests each death. Some breakable structures are of
			// another NPC type (Cryos stalagmites and the Citadel's are Interactable): they break, and the
			// objective does not count them. nObjective.GetRegisteredDestructibles gives this number.
			// INFERRED: the native count's own rule was not read; with every breakable counted the levels
			// with such structures could never reach the objective's gold.
			size_t CountObjectiveDestructibles() const;
			// nPlayer.PickupCrystal: the crystal into the player's first free slot (PickupCatalyst).
			void PickupCrystalFor(const PlayerPtr& player, const ObjectPtr& crystal) { PickupCatalyst(player, crystal); }

			// Overdrive (game/overdrive.h, OVERDRIVE).
			// A kill counted for this player (PlayerOf's id) moves its meter.
			void OnOverdriveKill(uint32_t playerId);
			// The HUD's overdrive button (action command 6): casts the Overdrive ability on the deployed hero
			// when the player may. False when refused.
			bool RequestOverdrive(const PlayerPtr& player, const ObjectPtr& hero);
			ObjectPtr OverdriveHero(const PlayerPtr& player) const;
			// nPlayer.StartOverdrive (0xa04fd0 -> 0x9c34e0), which the Overdrive ability calls 0.3 s in.
			bool StartOverdrive(const PlayerPtr& player);
			void UpdateOverdrive(float seconds);

			// Runs the ability's script. PayForCast decides first whether it may. request: the player's
			// request it answers (the step the client predicted and the request's sync), already answered.
			bool UseAbility(const ObjectPtr& object, const RakNet::CombatData& combatData,
				const std::optional<HeroAction::CastRequest>& request = std::nullopt);
			// Turns a player's hero toward what it casts at (see UseAbility), sent at once, right after the reply.
			void FaceCast(const ObjectPtr& caster, const ObjectPtr& target, const glm::vec3& cursor);
			// A player's request cast let go of its hero (its end, or nAbility.ReleaseAgent): the type-4
			// release to the hero's player, and the end of its busy window there (game/heroaction.h).
			void ReleaseHeroRequest(uint32_t objectId, uint8_t sync, const std::string& cause);
			// A player's request whose cast ended without paying: for a manual ability, the client is sent the
			// cooldown it really has (none), in place of the one the reply announced (HeroAction::MakeReplyTimes).
			void EndUnpaidRequest(uint32_t objectId, uint32_t abilityId, int32_t rank);
			void WeaponAttack(const ObjectPtr& attacker, uint32_t targetId, uint32_t abilityId, const std::tuple<float, float>& damageRange);
			void SwapCharacter(const PlayerPtr& player, uint32_t creatureIndex);
			// The ability InteractWithObject casts with hero as its agent (an obelisk's), 0 when it casts none:
			// loot and crystals are the server's own pickup, and a dead hero touches nothing.
			uint32_t GetInteractionAbility(const ObjectPtr& hero, uint32_t objectId) const;
			// hero: the hero the player's command is for. request: the request the cast answers, already
			// answered (Server::AnswerInteraction), so that its release reaches the client.
			void InteractWithObject(const PlayerPtr& player, const ObjectPtr& hero, uint32_t objectId,
				const std::optional<HeroAction::CastRequest>& request = std::nullopt);
			void CancelAction(const PlayerPtr& player, const ObjectPtr& object);

			// Loot
			void DropLoot(const PlayerPtr& player, uint64_t lootInstanceId);
			void DropLoot(const ObjectPtr& object, const ObjectPtr& targetObject, DropType dropType);
			void DropLoot();

			void DropCatalyst(const PlayerPtr& player, uint32_t catalystSlot);
			void DropCatalyst();

			// Orbs (docs/orbs.md): dropped orbs go at their noun's lifetime; a deployed hero inside a health
			// or mana orb's trigger box picks it up. Run by Update.
			void UpdateOrbs();
			// The orbs of a death drop or an obelisk's touch, by the client's rule (0x9ce140).
			void DropOrbs(const ObjectPtr& object);
			// How hurt the squads are, for the orb's kind (0x9faae0).
			SquadVitals GetSquadVitals() const;
			// ORB_DROPS, unless a check holds the drops off.
			bool OrbDropsOn() const;

			//
			void BeamOut(const PlayerPtr& player);

			// Server stuff
			void AddEffect();

			bool SendObjectCreate(const ObjectPtr& object);

			// A creature a script asks for (nObjectManager.CreateCreature), shown to every client.
			ObjectPtr SpawnCreature(uint32_t nounId, const glm::vec3& position, const glm::quat& orientation);
			// The room a creature of this radius has at `at` among the live creatures and `placed` (a wave
			// placed but not created yet): SpawnClearance, below 0 when it would stand on one.
			float SpawnRoom(const glm::vec3& at, float radius, const std::vector<SpawnFootprint>& placed) const;
			void SendPendingCreates();
			void SendObjectDelete(const ObjectPtr& object);
			void SendObjectDelete(const std::vector<ObjectPtr>& objects);
			// reliable: for a change that is sent once and that the level waits on (a door opening).
			void SendObjectUpdate(const ObjectPtr& object, bool reliable = false);
			// gate: the sync byte of the player's request whose predicted animation this is (0x53a1f0 skips
			// it for the hero's own client), 0 for any other. Stamped with the real clock.
			void SendAnimationState(const ObjectPtr& object, uint32_t state, bool overlay = false, float scale = 1.f, uint32_t gate = 0);
			void SendObjectGfxState(const ObjectPtr& object, uint32_t state);
			void SendServerEvent(const ServerEventBase& serverEvent);
			void SendServerEvent(const PlayerPtr& player, const ServerEventBase& serverEvent);
			void SendCombatEvent(const CombatEvent& combatEvent);
			void SendCooldownUpdate(const ObjectPtr& object, uint32_t id, uint64_t start, uint32_t duration);
			void SendModifierCreated(const ObjectPtr& object, const ModifierInstance& modifier);
			void SendModifierUpdated(const ObjectPtr& object, const ModifierInstance& modifier, bool restarted);
			void SendModifierDeleted(const ObjectPtr& object, uint32_t id);
			void SendLabsPlayerUpdate(const PlayerPtr& player);

		private:
			void TraceServerEvent(const ServerEventBase& serverEvent, std::string_view to);

			// Loot
			void PickupLoot(const PlayerPtr& player, const ObjectPtr& object);
			void PickupCatalyst(const PlayerPtr& player, const ObjectPtr& object);

			// An NPC walker's command that is not a stop (IsNpcWalker): a walk the server follows, sent
			// once as ObjectPlayerMove and then only as partial goals, or a turn or push that ends the
			// walk where the server has it. asked: something asked for it now (MoveObject), rather than
			// the update finding the locomotion changed, which waits out a turn sent just before.
			void MoveWalker(const ObjectPtr& object, bool held, bool asked);
			// ObjectPlayerMove to every client, remembered as the walker's last command.
			void SendWalkerCommand(const ObjectPtr& object, const Locomotion& locomotion);
			// LocomotionDataUnreliableUpdate: the point the clients walk the walker to (0x539810).
			void SendPartialGoal(const ObjectPtr& object, const glm::vec3& point);
			// Each update: the partial goals that are due for walking NPCs (WalkSends), and their POS lines.
			void UpdateWalkers();
			// Starts an NPC's walk along the navmesh from where it is toward `goal`, stopping `stop` short
			// (PlanWalk), and traces how it was planned. Gives whether a walk was under way before.
			bool PlanWalkerWalk(const ObjectPtr& object, const glm::vec3& goal, float stop);
			// The level's objectives, chosen and started once per game (docs/objectives.md).
			void StartLevelObjectives();
			// What the level's end needs each update: the exit, the squad wipe, a dead hero's swap.
			void UpdateLevelEnd();
			// RETURN TO SHIP (PlayerStatusUpdate 0x20) with LEVEL_END on: once the boss is dead, the
			// player's living hero beams out where it stands (ReturnToShip). A click while the hero is
			// dead or in reserve waits for a living one (INFERRED).
			void BeamOutAtLevelEnd(const PlayerPtr& player);
			// Each update: honours a kept RETURN TO SHIP click once the player has a living hero, and
			// makes LevelComplete due once no player still out there has one.
			void UpdateReturnToShip(uint64_t nowMs);
			// Each player's DNA, XP and four item rolls in mCashOutData, after its medals and chances: the
			// old placeholders (LOOT_REWARDS off, and the LEVEL_END off stand-in).
			void FillCashOutRewards();
			// LOOT_REWARDS: each player's chances from LootRules.lua for the chain's medals, and one item
			// per planet from the client's loot roll (docs/loot.md). Falls back to FillCashOutRewards,
			// loudly ("LOOT cash-out fell back", mCashOutFallback), when the loot data or rules failed.
			void FillLootRewards();
			// Every hero of every player is dead: the clients go to Game Over.
			void FailLevel();
			// The scheduler's tasks of this level (AddTask), cancelled.
			void CancelLevelTasks();
			// Every container of the level that holds an ObjectPtr or a Lua reference, emptied. Before the
			// world's teardown: Object holds sol references (mTickOverride), which must let go while their
			// Lua state still exists, and nothing may keep a level-1 object alive into level 2.
			void ReleaseLevelObjects();
			// Every value of one level back to a new level's. A level-scoped member added to Instance must
			// be added here or to ReleaseLevelObjects (docs/campaign.md, the leak contract).
			void ResetLevelValues();
			// A hero died (objective events are raised for every death).
			void OnHeroDeath(const ObjectPtr& hero);
			// Whether any player has a hero alive.
			bool AnyHeroAlive() const;
			// The player whose hero this is, or owns it (a pet, a shot); 0xFF for none.
			uint8_t PlayerOf(uint32_t objectId) const;

		private:
			std::unique_ptr<RakNet::Server> mServer;
			std::unique_ptr<ObjectManager> mObjectManager;
			std::unique_ptr<Lua> mLua;
			AnimationTrace mAnimationTrace;
			std::unique_ptr<ModifierSystem> mModifiers;
			std::unique_ptr<ScriptTriggerVolumes> mTriggerVolumes;
			std::unique_ptr<AbilityEventDelivery> mEventDelivery;
			std::unique_ptr<DamageEvents> mDamageEvents;
			std::unique_ptr<ActionEvents> mActionEvents;
			std::unique_ptr<LevelEncounters> mEncounters;
			std::unique_ptr<LevelDestructibles> mDestructibles;
			std::unique_ptr<HeroWalker> mHeroWalker;
			std::unique_ptr<HeroPositionCheck> mHeroPositionCheck;
			RecentDamage mRecentDamage;
			CastPursuit mCastPursuit;

			std::unordered_map<uint32_t, MarkerPtr> mMarkers;
			std::map<int64_t, PlayerPtr> mPlayers;
			// The hero each player last asked overdrive for, by player id (Instance::OverdriveHero).
			DeathAnimationResends mDeathResends;
			std::map<uint32_t, uint32_t> mOverdriveHeroes;
			// Each running overdrive's OverdriveModifier, by player id.
			std::map<uint32_t, uint32_t> mOverdriveModifiers;
			// SAVE_PROGRESSION_AT_LEAVE: per persona, what a leave would keep (RefreshProgressionAtLeave, on the
			// game's thread) and what a leave already posted (KeepProgressionAtLeave), under one mutex.
			struct LeaveKeep {
				SporeNet::UserPtr user;
				uint8_t index = 0;
				uint32_t progression = 0;
			};
			LeaveKeep ProgressionAtLeaveOf(const PlayerPtr& player) const;
			std::mutex mLeaveKeepMutex;
			std::map<int64_t, LeaveKeep> mLeaveKeep;
			std::map<int64_t, uint32_t> mLeaveKept;

			std::set<uint32_t> mEvents;
			// Creatures a script made this step; sent once it has set their owner and team.
			std::vector<ObjectPtr> mPendingCreates;
			// Objects whose moves are held (MoveHold); one entry per hold, so holds may nest.
			std::vector<uint32_t> mHeldMoves;

			std::vector<ObjectPtr> mObjects;
			std::vector<glm::vec3> mPlayerSpawnpoints;

			RakNet::ChainVoteData mChainData {};
			CampaignKeys mCampaignKeysForCheck {};
			struct LuaTraceSettings {
				std::string tracePath;
				std::string gapPath;
				std::function<void(const std::string&)> observer;
			};
			std::optional<LuaTraceSettings> mLuaTrace;
			void ApplyLuaTrace();
			RakNet::GameStateData mStateData {};

			CashOutData mCashOutData {};
			RewardLedger mRewardLedger;
			// LOOT_DROPS: the DNA objects and their amounts, the item containers and their items.
			std::map<uint32_t, int32_t> mDnaDrops;
			// Objects whose gravity force was set, and the velocity each pulled hero was last given.
			std::set<uint32_t> mGravitySources;
			std::map<uint32_t, glm::vec3> mGravityPulled;
			std::map<uint32_t, LootItem> mItemDrops;
			uint64_t mNextLootDropId = 1;
			std::unique_ptr<LootRandom> mLootRandom;
			std::string mCashOutFallback;

			Blaze::ReplicatedGameData mData {};

			uint64_t mGameStartTime = 0;
			uint64_t mGameTime = 0;
			uint64_t mGameTimeLua = 0;

			Level mLevel {};
			std::shared_ptr<const NavMesh> mNavMesh;

			bool mScriptsReady = false;
			bool mGameStarted = false;
			bool mLevelLoaded = false;
			bool mTeleportersCreated = false;
			bool mObelisksCreated = false;
			// The level was reached by Continue (its catalysts are resent after the deploy).
			bool mReachedByContinue = false;
			uint32_t mLevelCount = 1;

			// Dead mobs and when their bodies go (OnObjectDeath). Approximate: the time is not known yet.
			// A mob whose brain runs nBehavior_Death removes its own body; for it the list is a fallback
			// after the behavior's end (ScriptedCorpseDeadline).
			static constexpr uint64_t corpseMilliseconds = 10'000;
			struct Corpse {
				std::weak_ptr<Object> object;
				uint64_t deathMs = 0;
				bool scripted = false;
			};
			std::vector<Corpse> mCorpses;
			// Whose end-of-level kill each dead enemy counted for, so a revive gives it back.
			KillCredit mKillCredit;
			// A dead creature's collision before OnObjectDeath cleared it, given back at a revive.
			std::unordered_map<uint32_t, bool> mCollisionAtDeath;

			// The AI director (docs/director.md): the level's enemy types by section, and its spawn points.
			DefaultDirectorRandom mDirectorRandom;
			// The level after this one, prepared at LevelComplete for its vote (CHAIN_CONTINUE).
			std::optional<PreparedLevel> mNextLevel;
			uint32_t mPreparedLeader = 0;
			DirectorPool mDirectorPool {};
			DirectorSpawner mDirectorSpawner;
			// Where this update's director spawns go: a wave is placed whole before any of it is created.
			std::vector<SpawnFootprint> mDirectorWave;
			// The markersets the director chose for this run: every one of group "none" and one of each
			// other group (ChooseMarkersets).
			std::vector<std::string> mChosenMarkersets;
			// ClientDrawnMarkersets, once per level.
			std::optional<std::vector<std::string>> mClientDrawnMarkersets;
			uint32_t mDirectorDifficulty = 1;
			bool mDirectorBuilt = false;
			uint64_t mDirectorTime = 0;

			// The level's objectives, its clock, and how it ends (docs/objectives.md).
			std::unique_ptr<LevelObjectives> mLevelObjectives;
			std::unique_ptr<LevelExit> mLevelExit;
			LevelClock mLevelClock;
			LevelEnd mLevelEnd;
			BossState mBoss;
			KillTally mKillTally;
			bool mObjectivesStarted = false;
			bool mLevelExitCreated = false;
			// The death drop's resurrect orb rule (director +0x488 to +0x4ac), its draws, the dropped orbs'
			// expiry times and when each player last got an orb's "full" message.
			ResurrectOrbGate mResurrectOrbs;
			DirectorRandom* mOrbRandom = &mDirectorRandom;
			DefaultDirectorRandom mOrbScatterRandom;
			std::vector<std::pair<uint32_t, uint64_t>> mOrbExpiry;
			std::map<uint32_t, uint64_t> mOrbFullMs;
			// Which heroes are in each health or mana orb's trigger box, so a pickup comes on the way in.
			std::map<uint32_t, TriggerOccupancy> mOrbOccupancy;
			bool mOrbDropsForCheck = true;
			// When the deployed hero of each player died, for the swap fallback.
			std::map<uint8_t, uint64_t> mDeadHeroSince;
			// A player whose hero is dead gets a living one after this long if it asks for none
			// (INFERRED: whether the client sends that swap is not settled).
			static constexpr uint64_t deadHeroSwapMs = 10'000;
			// After LevelComplete, a DebugPing has the client, by then in the vote, ask for the vote's
			// data. The fade to the vote takes 1 s (0x4ef8b0(2, 1.0)).
			static constexpr uint64_t votePingDelayMs = 1500;
			uint64_t mVotePingAtMs = 0;
			// The players whose hero RETURN TO SHIP took out, and when LevelComplete follows.
			ReturnToShip mReturnToShip;
			// The resurrect orb's "full" message goes out at most every 2 s (sim+0x39ea0, 0x9bce10).
			uint64_t mResurrectOrbFullMs = 0;
			// Kills and damage per player, for the vote's end-of-level panel (ChainVoteData).
			std::array<RakNet::PlanetData, 4> mLevelResults {};

			friend class GameManager;
	};

	using InstancePtr = std::shared_ptr<Instance>;

	// Holds an object's moves for its lifetime (Instance::HoldMoves), and releases them even if a
	// script call in between fails. Every move made meanwhile goes unsent, not only a stop.
	class MoveHold {
		public:
			MoveHold(Instance& game, uint32_t objectId) : mGame(game), mObjectId(objectId) { mGame.HoldMoves(mObjectId); }
			~MoveHold() { mGame.ReleaseMoves(mObjectId); }
			MoveHold(const MoveHold&) = delete;
			MoveHold& operator=(const MoveHold&) = delete;

		private:
			Instance& mGame;
			uint32_t mObjectId;
	};
}

#endif
