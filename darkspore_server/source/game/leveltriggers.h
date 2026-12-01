#ifndef _GAME_LEVELTRIGGERS_HEADER
#define _GAME_LEVELTRIGGERS_HEADER

// Include
#include "level.h"
#include "triggerarea.h"
#include "triggeroccupancy.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

// Game
namespace Game {
	// The area a level trigger covers, as the client's 0xa16f40 builds its physics volume: centred
	// on the marker plus the volume's offset (not turned), a box of the data's full sizes (the
	// client halves them) turned with the marker about the up axis. Approximate: a capsule is taken
	// as a sphere of its radius; no 1-1 trigger is one.
	TriggerArea LevelTriggerArea(const TriggerVolumeData& volume, const glm::vec3& position, const glm::vec3& rotationDegrees);

	// The radius of a horde or boss trigger's area record, as the client's 0x9fae10: a sphere's
	// radius, a box's sqrt(width^2 + length^2) of its full sizes, a capsule's radius. The client
	// drops the spike points inside it at load (0x9fd490).
	float SpawnTriggerReach(const TriggerVolumeData& volume);

	// Whether a marker starts a horde or the boss: a SpawnPoint_HordeTrigger or SpawnPoint_DirectorBoss
	// (0x9fa9b0 kinds 6 and 9) with a spawnTrigger.
	bool IsEncounterMarker(const Marker& marker);

	// SpawnTriggerArea
	// Where a horde or boss trigger reaches, as the client's area record (0x9fae10).
	struct SpawnTriggerArea {
		glm::vec3 center { 0.f };
		float radius = 0.f;
	};

	// The horde and boss trigger areas of a markerset's markers.
	std::vector<SpawnTriggerArea> SpawnTriggerAreas(const Markerset& markerset);

	// Whether a point lies in one of the areas, which drops a spike point there at load (0x9fd490).
	bool InSpawnTriggerArea(const glm::vec3& position, const std::vector<SpawnTriggerArea>& areas);

	// LevelTriggerCallbacks
	// What a trigger runs when it fires one way, as the client's record keeps them (0xa16f40).
	struct LevelTriggerCallbacks {
		std::string native; // onEnter / onExit: a callback registered by name (0xa173a0)
		std::string event; // the named level event (events.onEnterEvent / onExitEvent)
		std::string lua; // luaCallbackOnEnter / OnExit: a dotted Lua function name
	};

	// LevelTriggerSpec
	struct LevelTriggerSpec {
		TriggerArea area = TriggerArea::Sphere(glm::vec3(0.f), 0.f);
		TriggerVolumeActivationType activation = TriggerVolumeActivationType::AnyObject;
		// timeToActivate (record + 0x30): enter only after this long inside.
		float dwellSeconds = 0.f;
		// triggerOnceOnly (record + 0x3c).
		bool onceOnly = false;
		// What the trigger belongs to (record + 0x64): the marker whose spawnTrigger it is, or the
		// gate it was made for. nGameDirector.ActivateHordeSpawn starts the encounter of this.
		uint32_t ownerId = 0;
		LevelTriggerCallbacks enter;
		LevelTriggerCallbacks exit;
	};

	// TriggerOccupant
	// An object that may set level triggers off.
	struct TriggerOccupant {
		uint32_t id = 0;
		glm::vec3 position { 0.f };
		float bodyRadius = 0.f;
		// The player slot (0 to 3, object + 0x55) of an object a player controls, otherwise -1.
		int32_t playerSlot = -1;
	};

	// LevelTriggerEvent
	// A trigger that passed its activation test and its dwell, for one object.
	struct LevelTriggerEvent {
		uint32_t handle = 0;
		uint32_t objectId = 0;
		bool enter = true;
	};

	// LevelTriggerHandler
	// What a fire calls, by name. A handler may add or remove triggers.
	class LevelTriggerHandler {
		public:
			virtual ~LevelTriggerHandler() = default;

			// A native callback; nothing when no callback has that name, as an empty slot in the
			// client's record. Otherwise whether it took the fire.
			virtual std::optional<bool> CallNative(const std::string& name, uint32_t handle, uint32_t objectId) = 0;
			virtual void RaiseEvent(const std::string& event, uint32_t handle, uint32_t objectId) = 0;
			// A Lua callback with (handle, object id), as 0xa15f00 calls it. True only when it ran
			// and gave back true.
			virtual bool CallLua(const std::string& name, uint32_t handle, uint32_t objectId) = 0;
	};

	// LevelTriggers
	// The level's own trigger volumes (spawnTrigger, a gate's teleporter volume), as the client keeps
	// them in its trigger pool (0xa16f40): numbered handles, the activation types with their player
	// slots, the dwell timer and once only. Pure: the instance passes where objects are and runs
	// what fires. Script volumes stay in ScriptTriggerVolumes.
	class LevelTriggers {
		public:
			// Returns the trigger's handle, never 0.
			uint32_t Add(const LevelTriggerSpec& spec);
			bool Remove(uint32_t handle);

			const LevelTriggerSpec* Get(uint32_t handle) const;
			// Whether the trigger has fired (record + 0x3e), which ends a once-only one.
			bool HasFired(uint32_t handle) const;
			// Makes a spent once-only trigger fire again (the self-checks replay a zone).
			void Rearm(uint32_t handle);
			size_t Count() const;

			// One tick. players is how many players are in the game, for AllPlayers. Exits come before
			// enters, and a dwell that runs out fires its enter in the same tick.
			std::vector<LevelTriggerEvent> Update(const std::vector<TriggerOccupant>& occupants, uint32_t players, float elapsedSeconds);

			// An object leaves the world: it exits every trigger it is in.
			std::vector<LevelTriggerEvent> OnObjectRemoved(uint32_t objectId, int32_t playerSlot);

			// Runs a trigger's callbacks for one event, as the client's 0xa15fb0: a once-only trigger
			// that fired does nothing. Without a named event the native callback alone decides the
			// fire. With one, a trigger without a native callback raises it at once; with one, only
			// when the callback takes the fire. The Lua callback runs after either, and its true
			// answer counts only when nothing else ran.
			void Fire(const LevelTriggerEvent& event, LevelTriggerHandler& handler);

		private:
			static constexpr size_t playerSlots = 4;

			struct DwellTimer {
				uint32_t objectId = 0;
				float elapsed = 0.f;
				bool entered = false;
			};

			struct Trigger {
				LevelTriggerSpec spec;
				TriggerOccupancy occupancy;
				// Which players are inside (record + 0x44 + slot), for FirstPlayerIn and AllPlayers.
				std::array<bool, playerSlots> playersInside {};
				std::vector<DwellTimer> timers;
				bool fired = false;
			};

			// 0xa16130 and 0xa161d0. They also keep the player slots.
			static bool PassesEnter(Trigger& trigger, int32_t playerSlot, uint32_t players);
			static bool PassesExit(Trigger& trigger, int32_t playerSlot);

			void Enter(uint32_t handle, Trigger& trigger, const TriggerOccupant& occupant, uint32_t players, std::vector<LevelTriggerEvent>& events);
			void Exit(uint32_t handle, Trigger& trigger, uint32_t objectId, int32_t playerSlot, std::vector<LevelTriggerEvent>& events);

		private:
			std::map<uint32_t, Trigger> mTriggers;
			// The player slot an object had when it last came into a trigger, for its exit.
			std::map<uint32_t, int32_t> mSlots;
			uint32_t mNextHandle = 1;
	};
}

#endif
