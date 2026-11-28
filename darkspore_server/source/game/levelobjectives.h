#ifndef _GAME_LEVELOBJECTIVES_HEADER
#define _GAME_LEVELOBJECTIVES_HEADER

// Include
#include "objectivesystem.h"

#define SOL_SAFE_FUNCTION_OBJECTS 1
#define SOL_PRINT_ERRORS 1
#include <sol/sol.hpp>

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

// Game
namespace Game {
	class Lua;

	// LevelObjectives
	// Runs the game's objective scripts (lua/objective_*.lua) for the level, on top of the rules in
	// ObjectiveSystem. Each running objective has its own context, the client's per-objective thread
	// (instance +8, 0xa1ee80): Init, HandleEvent and ObjectiveStatus all see the same private table,
	// and that table is nil until the script creates it (nThreadData.GetPrivateTable, 0x9ff350), which
	// the obelisk objectives count on to count their obelisks once.
	class LevelObjectives {
		public:
			// The functions an objective script sets by number (nObjectiveFns, GlobalDefinitions.lua).
			enum class Function : int {
				Init = 1,
				HandleEvent = 2,
				ObjectiveStatus = 3
			};

			using UpdateSender = std::function<void(const ObjectiveUpdate&)>;

			explicit LevelObjectives(Lua& lua);
			~LevelObjectives();

			ObjectiveSystem& GetSystem() { return mSystem; }
			const ObjectiveSystem& GetSystem() const { return mSystem; }

			// Where a script's send goes (ObjectiveUpdated to every client).
			void SetUpdateSender(UpdateSender sender) { mSendUpdate = std::move(sender); }

			// nObjective.RegisterObjective (0xa116d0): the definition from the table's fields, and the
			// table for its functions. A second registration of a name is ignored.
			void Register(const std::string& name, const sol::table& script);

			// Runs every objective script once, each registering itself. They are named after their
			// file, not after what they register (objective_Obelisks.lua is TouchAllObelisks).
			// Answers how many failed to load.
			size_t LoadScripts();

			// Starts an objective: its context, then its Init. False when ObjectiveSystem refuses it.
			bool Start(uint32_t id);

			// The script's data setters: write by the slot rules, then, when send is set, tell every
			// client. Kind 0 is int, 1 float, 2 GUID.
			enum class DataKind : uint8_t { Int, Float, GUID };
			void SetData(DataKind kind, uint32_t id, double player, double slot, double value, bool send, bool show);

			// SendObjectiveEvent (0xa06750 -> 0xa1f110): HandleEvent(type, eventId) of every running
			// objective that handles the type, each in its own context.
			void SendEvent(uint32_t eventId);

			// A death, raised by the engine as the original server did (INFERRED from what the scripts
			// read): Death with GUID slot 1 the dead and slot 2 the killer.
			void RaiseDeath(uint32_t deadId, uint32_t killerId);

			// The medals at the level's end: ObjectiveStatus(player) of every running objective for each
			// player in the game, into the record's state. A script that fails, or gives no medal,
			// counts as Failed (INFERRED).
			void Score(const std::vector<uint8_t>& players);

			// The context an objective's functions run in, for CallFunctionInContext; nil when it is not running.
			sol::object GetContext(uint32_t id, lua_State* L) const;

		private:
			// Runs one of the objective's functions in its context. Answers whether it ran without an error.
			bool Call(uint32_t id, Function function, const std::vector<double>& arguments);

		private:
			Lua& mLua;
			ObjectiveSystem mSystem;
			std::unordered_map<uint32_t, sol::table> mScripts;
			std::unordered_map<uint32_t, sol::table> mContexts;
			UpdateSender mSendUpdate;
	};
}

#endif
