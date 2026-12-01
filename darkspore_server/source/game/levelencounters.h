#ifndef _GAME_LEVELENCOUNTERS_HEADER
#define _GAME_LEVELENCOUNTERS_HEADER

// Include
#include "director.h"
#include "pathcut.h"
#include "directorstate.h"
#include "hordeencounter.h"
#include "level.h"
#include "levelevents.h"
#include "leveltriggers.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

// Game
namespace Game {
	class Instance;
	class Object;

	// EncounterDirector
	// What the encounters need from the level's director: its pool, rolls and enemy lists.
	struct EncounterDirector {
		const DirectorPool* pool = nullptr;
		DirectorRandom* random = nullptr;
		uint32_t difficulty = 1;
		// The levelConfig and planetConfig minions (BuildHordeGroup's asset lists).
		std::vector<DirectorClassEntry> assetMinions;
		std::vector<DirectorClassEntry> levelBosses;
		std::vector<DirectorClassEntry> planetBosses;
		std::vector<DirectorClassEntry> captains;
		// The leader the level was prepared with (Instance::PrepareLevel), which the vote preloaded; the
		// final fight spawns it after its own roll (whose draws stay as they were). 0: the roll's.
		uint32_t preparedLeader = 0;
	};

	// LevelEncounters
	// A level's hordes and its boss fight: the spawnTrigger volumes of the director's horde and boss
	// markers, the doors, gates and spawners that listen for their events, the encounters they start,
	// and DirectorState for the HUD (docs/director.md). Also the level's plain trigger zones
	// (triggerComponent), whose Lua runs the tutorial unlocks. The instance hands it the chosen markersets
	// once, then updates it every tick. The rules live in LevelTriggers, LevelEvents and
	// HordeEncounter; this class only joins them to the world.
	class LevelEncounters final : private LevelTriggerHandler {
		public:
			explicit LevelEncounters(Instance& game);
			~LevelEncounters();

			// Reads one chosen markerset: its horde and boss triggers, doors, gates and spawners.
			void AddMarkerset(const std::string& name, const Markerset& markerset);
			void SetDirector(EncounterDirector director);

			// The horde doors, as networked objects in their default state (collision off, "default
			// opened"). INFERRED: they are part of the level from its start; darkspin made them when
			// a horde started. Once per game.
			void CreateDoors();

			// One tick: triggers, encounters, the spawned creatures' setup and DirectorState.
			void Update();

			// nGameDirector.ActivateHordeSpawn (0xa05920): starts the encounter of a trigger's owner
			// (record + 0x64). The client's own is a stub (0xa23560).
			bool ActivateHordeSpawn(uint32_t triggerHandle);

			// nGameDirector.IsHordeActive (director + 0x48c). IsBossDead (+0x10) is the instance's
			// BossState, which sets mbBossComplete here.
			bool IsHordeActive() const;

			DirectorStateTracker& GetDirectorState();
			const DirectorStateTracker& GetDirectorState() const;

			const LevelTriggers& GetTriggers() const;
			void RearmTrigger(uint32_t handle);
			// The trigger made from a marker's spawnTrigger, 0 for none.
			uint32_t GetTriggerOf(uint32_t markerId) const;
			// The trigger made from a marker's triggerComponent, 0 for none.
			uint32_t GetZoneTriggerOf(uint32_t markerId) const;
			// The encounter a horde or boss marker starts, null for none.
			const HordeEncounter* GetEncounter(uint32_t markerId) const;
			// The objects made for the doors, by marker.
			const std::map<uint32_t, uint32_t>& GetDoors() const;
			// The doors that stand closed now (collision on), as boxes on the ground for HeroWalker: the door
			// noun's cSPBoundingBox times the object's scale, turned as the object. Only the client's physics
			// holds heroes behind a closed horde door (they are not in the navmesh, affectsNavMesh false).
			// INFERRED: that its collision shape is that box (the noun's model is builtins!sphere, its physics
			// DefaultPhysics.prop).
			std::vector<GroundBox> GetClosedDoorBoxes() const;

			// What the level's encounters are, for the checks (docs/campaign.md's per-level table).
			struct Summary {
				size_t hordes = 0;
				size_t bosses = 0;
				uint32_t bossMarker = 0;
				uint32_t bossLeader = 0;
				bool bossStarted = false;
				size_t gates = 0;
				size_t zones = 0;
				size_t doors = 0;
				// The ordinary hordes' trigger markers, in marker order.
				std::vector<uint32_t> hordeMarkers;
				// The tunnels (LEVEL_TUNNELS), by marker.
				std::vector<uint32_t> tunnelMarkers;
			};
			Summary Summarize() const;

			// The doors, gates and spawners of the markerset an encounter's marker is in, and the state they
			// are in now, for the checks: a door is closed with collision on and "door closed" shown, opened
			// with collision off and "door opened" (its default "default opened" is neither).
			struct Parts {
				size_t doors = 0;
				size_t doorsClosed = 0;
				size_t doorsOpened = 0;
				size_t gates = 0;
				size_t gatesOn = 0;
				size_t spawners = 0;
			};
			Parts CountParts(uint32_t encounterMarker) const;

			// A tunnel's trigger and its two ends' positions (the tunnel's marker, the far end's), for the checks.
			struct TunnelEnds {
				uint32_t trigger = 0;
				glm::vec3 at {};
				glm::vec3 out {};
			};
			std::optional<TunnelEnds> GetTunnel(uint32_t markerId) const;

		private:
			struct Encounter {
				uint32_t markerId = 0;
				std::string scope;
				bool isBoss = false;
				uint32_t leaderNoun = 0;
				std::string deathEvent;
				uint32_t trigger = 0;
				std::unique_ptr<HordeEncounter> state;
			};

			struct Gate {
				uint32_t markerId = 0;
				uint32_t destinationId = 0;
				uint32_t trigger = 0;
			};

			// Something to do once the client knows a spawned creature (SendPendingCreates): anything
			// sent about it before that names an object the client has not got.
			struct AfterCreate {
				uint32_t objectId = 0;
				uint32_t encounterMarker = 0;
				bool leader = false;
				// A door's defaultGfxState, sent as SetObjectGfxState once the client has the door.
				uint32_t gfxState = 0;
			};

			// LevelTriggerHandler
			std::optional<bool> CallNative(const std::string& name, uint32_t handle, uint32_t objectId) override;
			void RaiseEvent(const std::string& event, uint32_t handle, uint32_t objectId) override;
			bool CallLua(const std::string& name, uint32_t handle, uint32_t objectId) override;

			void Raise(const std::string& scope, const std::string& event, uint32_t sourceMarker);
			void RunListener(uint32_t markerId, const std::string& callback, uint32_t sourceMarker);
			void SetDoor(uint32_t markerId, bool closed);
			void ActivateGate(uint32_t markerId);
			void DeactivateGate(uint32_t markerId);
			bool TeleportThroughGate(uint32_t handle, uint32_t objectId);
			// TunnelTeleporter_OnEnter (0xa1c820) for a hero in a tunnel's box: TunnelTeleporterModifier on it.
			bool EnterTunnel(uint32_t handle, uint32_t objectId);

			bool StartEncounter(Encounter& encounter);
			void UpdateEncounter(Encounter& encounter, uint64_t now);
			void SpawnWave(Encounter& encounter);
			void SpawnLeader(Encounter& encounter);
			void FinishEncounter(Encounter& encounter);
			void SetUpCreated();
			void UpdateDirectorState();

			std::vector<std::shared_ptr<Object>> DeployedHeroes() const;
			std::vector<TriggerOccupant> GatherOccupants(uint32_t& players) const;
			bool IsGone(uint32_t objectId) const;
			Encounter* FindEncounter(uint32_t markerId);
			void ReportOnce(const std::string& line);

		private:
			Instance& mGame;
			EncounterDirector mDirector;

			LevelTriggers mTriggers;
			LevelEvents mEvents;
			DirectorStateTracker mDirectorState;

			std::map<uint32_t, MarkerPtr> mMarkers;
			std::map<uint32_t, std::string> mScopes;
			std::map<uint32_t, Encounter> mEncounters;
			std::map<uint32_t, Gate> mGates;
			// A tunnel's marker, its other end's marker and its trigger, by marker (LEVEL_TUNNELS).
			struct Tunnel {
				uint32_t markerId = 0;
				uint32_t destinationId = 0;
				uint32_t trigger = 0;
			};
			std::map<uint32_t, Tunnel> mTunnels;
			// The plain trigger zones (triggerComponent), by marker: their trigger handles.
			std::map<uint32_t, uint32_t> mZones;
			std::vector<uint32_t> mDoorMarkers;
			std::map<uint32_t, uint32_t> mDoors;
			std::vector<AfterCreate> mAfterCreate;
			std::set<std::string> mReported;

			uint64_t mLastUpdate = 0;
			bool mDoorsCreated = false;
	};
}

#endif
