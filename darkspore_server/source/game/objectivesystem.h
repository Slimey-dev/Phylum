#ifndef _GAME_OBJECTIVESYSTEM_HEADER
#define _GAME_OBJECTIVESYSTEM_HEADER

// Include
#include "objectivepackets.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Game
namespace Game {
	// nObjectiveEvents (GlobalDefinitions.lua): the bits an objective's handledEvents picks from.
	namespace ObjectiveEvents {
		enum : uint32_t {
			TouchedObelisk = 1,
			Damage = 2,
			Death = 4,
			FullClear = 8,
			ModifierCreated = 16,
			ActivateAffix = 32,
			Heal = 64,
			TouchedHealthObelisk = 128
		};
	}

	// nObjectiveStatus (GlobalDefinitions.lua), the medal a record carries per player.
	enum class ObjectiveStatus : uint8_t {
		InProgress = 0,
		Failed = 1,
		Bronze = 2,
		Silver = 3,
		Gold = 4
	};

	// ObjectiveDefinition
	// What a script registers (nObjective.RegisterObjective, client 0xa116d0), as the client's
	// reflection fills it (type 0x69453e, fields at definition +0x64..+0x80).
	struct ObjectiveDefinition {
		// The hash of the registered name, lowercased (0xad9b60, as utils::hash_id).
		uint32_t id = 0;
		std::string name;

		uint32_t descriptionText = 0;		// +0x64
		uint32_t progressText = 0;			// +0x68
		uint32_t errorText = 0;				// +0x6c
		bool groupObjective = false;		// +0x70: one medal for the whole group (state[0])
		uint32_t handledEvents = 0;			// +0x74
		bool requiredObjective = false;		// +0x78: left off the end-of-level list (0x43ed00)
		bool timeObjectiveRequires = false;	// +0x79
		uint32_t progressVoiceOver = 0;		// +0x7c
		uint32_t completedVoiceOver = 0;	// +0x80
	};

	// ObjectiveSystem
	// The level's objectives: the definitions scripts register, the ones running this level with
	// their per-player state and data, and the events scripts raise for them. Ported from the client's
	// own objective code (0xa1e800-0xa1f5c0), whose packets it never sent. The scripts themselves run
	// in LevelObjectives; this class keeps only the rules, so they can be tested.
	class ObjectiveSystem {
		public:
			static constexpr size_t players = ObjectiveRecord::players;
			static constexpr size_t slots = ObjectiveRecord::slots;
			// kAllPlayers: a write to every player's slot.
			static constexpr uint32_t allPlayers = 255;
			// Every objective event has eight data slots (0xa1f5c0).
			static constexpr size_t eventSlots = 8;
			// The HUD tracker shows five objectives (0x41d300 loops five slots), and so does the
			// end-of-level list (0x43ed00); more would never be seen.
			static constexpr size_t mostRunning = 5;

			// A second registration of a name is ignored (0xa116d0, outside a reload).
			bool Define(ObjectiveDefinition definition);
			const ObjectiveDefinition* Find(uint32_t id) const;
			const ObjectiveDefinition* FindByName(const std::string& name) const;
			size_t CountDefinitions() const { return mDefinitions.size(); }

			// Starts the objective for this level, with every state in progress and every slot 0.
			// Not one that is unknown, already running, or past mostRunning.
			bool Start(uint32_t id);
			bool IsRunning(uint32_t id) const;
			// In the order they started, which is the order the client lists them.
			std::vector<uint32_t> GetRunning() const;
			void Clear();

			// The slot rules of SetObjectiveIntData (0xa05e70 -> 0xa1ed60): the player is a byte, 0-3
			// or allPlayers (all four); the slot 0-2; anything else writes nothing. The value is
			// rounded to the nearest integer, as x87 does. Answers whether it wrote.
			bool SetInt(uint32_t id, double player, double slot, double value);
			// GetObjectiveIntData (0xa06090 -> 0xa1ed20): allPlayers reads player 0, anything out of range 0.
			int32_t GetInt(uint32_t id, double player, double slot) const;
			// SetObjectiveFloatData (0xa06130 -> 0xa1ee10) tests player < 4 first, so allPlayers writes nothing.
			bool SetFloat(uint32_t id, double player, double slot, float value);
			float GetFloat(uint32_t id, double player, double slot) const;
			// GUIDs share the int slots (0xa063e0, 0xa06640).
			bool SetGUID(uint32_t id, double player, double slot, uint32_t value);
			uint32_t GetGUID(uint32_t id, double player, double slot) const;

			// The medal a player earned, from the scoring at the level's end.
			void SetState(uint32_t id, uint32_t player, ObjectiveStatus state);
			ObjectiveStatus GetState(uint32_t id, uint32_t player) const;

			std::optional<ObjectiveRecord> GetRecord(uint32_t id) const;
			std::vector<ObjectiveRecord> GetRecords() const;

			// What a script's send asks the client to show (INFERRED: the client's send, 0x6a2250, is an
			// empty stub that gets the objective, the player and show). The state stays in progress: the
			// medals come with ObjectivesComplete. The voiceover is the definition's progressVoiceOver
			// when shown. The data is that player's, player 0's for allPlayers. Nothing for a player the
			// client would write out of bounds with.
			std::optional<ObjectiveUpdate> MakeUpdate(uint32_t id, double player, bool show) const;

			// Objective events (CreateObjectiveEvent 0xa066f0 -> 0xa1f5c0). Ids start at 1.
			uint32_t CreateEvent(uint32_t type);
			bool DestroyEvent(uint32_t eventId);
			bool HasEvent(uint32_t eventId) const;
			uint32_t GetEventType(uint32_t eventId) const;
			// Slots 0-7 share one store, whatever their type. An unknown event or slot reads 0 and
			// writes nothing (0xa06830-0xa06c80).
			bool SetEventInt(uint32_t eventId, double slot, double value);
			int32_t GetEventInt(uint32_t eventId, double slot) const;
			bool SetEventFloat(uint32_t eventId, double slot, float value);
			float GetEventFloat(uint32_t eventId, double slot) const;
			bool SetEventGUID(uint32_t eventId, double slot, uint32_t value);
			uint32_t GetEventGUID(uint32_t eventId, double slot) const;

			// The running objectives an event of this type goes to, in start order (SendObjectiveEvent
			// 0xa06750 -> 0xa1f110: every one whose handledEvents has the type).
			std::vector<uint32_t> GetHandlers(uint32_t eventType) const;

		private:
			struct Running {
				uint32_t id = 0;
				ObjectiveRecord record;
			};

			struct Event {
				uint32_t type = 0;
				std::array<uint32_t, eventSlots> slots {};
			};

			Running* FindRunning(uint32_t id);
			const Running* FindRunning(uint32_t id) const;

			// Writes raw bits to the slots the client's int setter would (both int and GUID).
			bool WriteSlot(uint32_t id, double player, double slot, uint32_t bits);
			uint32_t ReadSlot(uint32_t id, double player, double slot) const;

			Event* FindEvent(uint32_t eventId);
			const Event* FindEvent(uint32_t eventId) const;

		private:
			std::unordered_map<uint32_t, ObjectiveDefinition> mDefinitions;
			std::vector<Running> mRunning;
			std::unordered_map<uint32_t, Event> mEvents;
			uint32_t mNextEventId = 1;
	};

	// The objectives a level starts with, by registered name. The original server chose them and
	// the choice is lost (INFERRED; the client never reads Level+0x64): FinishLevelQuickly first,
	// since the HUD shows the level clock only while it is listed (0x4231ba), then the level's list
	// in order, leaving out any objective skipReason gives a reason for, up to mostRunning in all.
	struct ObjectiveChoice {
		std::vector<std::string> chosen;
		// Each left-out objective with why.
		std::vector<std::pair<std::string, std::string>> skipped;
	};
	ObjectiveChoice ChooseLevelObjectives(const std::vector<std::string>& levelList,
		const std::function<std::optional<std::string>(const std::string&)>& skipReason);

	// The objective the HUD's level clock needs.
	constexpr const char* finishLevelQuicklyName = "FinishLevelQuickly";
}

#endif
