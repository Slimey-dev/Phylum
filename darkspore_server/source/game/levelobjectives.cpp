// Include
#include "levelobjectives.h"

#include "lua.h"

#include "utils/functions.h"

#include <cmath>
#include <filesystem>
#include <format>
#include <iostream>

// Game
namespace Game {
	namespace {
		// A reflected field as the client reads it: a number (a GUID, a hash or a bit set) or 0.
		uint32_t NumberField(const sol::table& table, const char* name) {
			const sol::object value = table[name];
			if (value.get_type() != sol::type::number) {
				return 0;
			}
			const double number = value.as<double>();
			return std::isfinite(number) ? static_cast<uint32_t>(static_cast<int64_t>(number)) : 0u;
		}

		bool BoolField(const sol::table& table, const char* name) {
			const sol::object value = table[name];
			switch (value.get_type()) {
				case sol::type::none:
				case sol::type::lua_nil:
					return false;
				case sol::type::boolean:
					return value.as<bool>();
				default:
					return true;
			}
		}
	}

	LevelObjectives::LevelObjectives(Lua& lua) : mLua(lua) {}

	LevelObjectives::~LevelObjectives() = default;

	void LevelObjectives::Register(const std::string& name, const sol::table& script) {
		ObjectiveDefinition definition;
		definition.id = utils::hash_id(name);
		definition.name = name;
		definition.descriptionText = NumberField(script, "descriptionText");
		definition.progressText = NumberField(script, "progressText");
		definition.errorText = NumberField(script, "errorText");
		definition.groupObjective = BoolField(script, "groupObjective");
		definition.handledEvents = NumberField(script, "handledEvents");
		definition.requiredObjective = BoolField(script, "requiredObjective");
		definition.timeObjectiveRequires = BoolField(script, "timeObjectiveRequires");
		definition.progressVoiceOver = NumberField(script, "progressVoiceOver");
		definition.completedVoiceOver = NumberField(script, "completedVoiceOver");

		const auto id = definition.id;
		if (mSystem.Define(std::move(definition))) {
			mScripts[id] = script;
		}
	}

	size_t LevelObjectives::LoadScripts() {
		const std::filesystem::path folder = "data/serverdata/lua";
		if (!std::filesystem::exists(folder)) {
			return 0;
		}

		sol::state_view state(mLua.GetState());
		sol::protected_function require = state["require"];

		size_t failed = 0;
		for (const auto& entry : std::filesystem::directory_iterator(folder)) {
			const auto name = entry.path().filename().string();
			if (entry.path().extension() != ".lua" || !utils::string_iequals(std::string_view(name).substr(0, 10), "objective_")) {
				continue;
			}

			// The name the game's own scripts ask for them by (ability_pickupquestcrystal), so a script
			// already loaded that way is not run twice.
			sol::protected_function_result result = require("Objectives!" + name);
			if (!result.valid()) {
				sol::error error = result;
				std::cout << error.what() << std::endl;
				++failed;
			}
		}
		return failed;
	}

	bool LevelObjectives::Start(uint32_t id) {
		if (!mSystem.Start(id)) {
			return false;
		}

		// The client's thread for an objective starts with no private table (0x9ff350 gives nil until
		// 0x9ff2b0 makes one). Abilities and modifiers keep the adapter's own rule.
		sol::state_view state(mLua.GetState());
		sol::table context = state.create_table();
		context["objectiveId"] = id;
		context["privateTableUntilCreated"] = true;
		mContexts[id] = context;

		Call(id, Function::Init, {});
		return true;
	}

	void LevelObjectives::SetData(DataKind kind, uint32_t id, double player, double slot, double value, bool send, bool show) {
		bool written = false;
		switch (kind) {
			case DataKind::Int:
				written = mSystem.SetInt(id, player, slot, value);
				break;
			case DataKind::Float:
				written = mSystem.SetFloat(id, player, slot, static_cast<float>(value));
				break;
			case DataKind::GUID:
				written = mSystem.SetGUID(id, player, slot, std::isfinite(value) ? static_cast<uint32_t>(static_cast<int64_t>(value)) : 0u);
				break;
		}

		// The client's setters only send what they wrote (0xa1ed60 returns first).
		if (!written || !send || !mSendUpdate) {
			return;
		}
		if (const auto update = mSystem.MakeUpdate(id, player, show)) {
			mSendUpdate(*update);
		}
	}

	void LevelObjectives::SendEvent(uint32_t eventId) {
		const auto type = mSystem.GetEventType(eventId);
		if (!mSystem.HasEvent(eventId)) {
			return;
		}

		// The client then gives the event to the running affixes too (pool 0x1b5c550b); none run here.
		for (const auto id : mSystem.GetHandlers(type)) {
			Call(id, Function::HandleEvent, { static_cast<double>(type), static_cast<double>(eventId) });
		}
	}

	void LevelObjectives::RaiseDeath(uint32_t deadId, uint32_t killerId) {
		if (mSystem.GetHandlers(ObjectiveEvents::Death).empty()) {
			return;
		}

		const auto eventId = mSystem.CreateEvent(ObjectiveEvents::Death);
		mSystem.SetEventGUID(eventId, 1, deadId);
		mSystem.SetEventGUID(eventId, 2, killerId);
		SendEvent(eventId);
		mSystem.DestroyEvent(eventId);
	}

	void LevelObjectives::Score(const std::vector<uint8_t>& players) {
		for (const auto id : mSystem.GetRunning()) {
			const auto it = mContexts.find(id);
			for (const auto player : players) {
				if (player >= ObjectiveSystem::players) {
					continue;
				}

				auto status = ObjectiveStatus::Failed;
				if (it != mContexts.end()) {
					it->second["result"] = sol::lua_nil;
					if (Call(id, Function::ObjectiveStatus, { static_cast<double>(player) })) {
						const sol::object result = it->second["result"];
						if (result.get_type() == sol::type::number) {
							const auto value = static_cast<int64_t>(result.as<double>());
							if (value >= static_cast<int64_t>(ObjectiveStatus::Failed) && value <= static_cast<int64_t>(ObjectiveStatus::Gold)) {
								status = static_cast<ObjectiveStatus>(value);
							}
						}
					}
				}
				mSystem.SetState(id, player, status);
				mLua.Trace(std::format("OBJECTIVE score objective={} player={} medal={}", id, player, static_cast<uint32_t>(status)));
			}
		}
	}

	sol::object LevelObjectives::GetContext(uint32_t id, lua_State* L) const {
		if (const auto it = mContexts.find(id); it != mContexts.end()) {
			return it->second;
		}
		return sol::make_object(L, sol::lua_nil);
	}

	bool LevelObjectives::Call(uint32_t id, Function function, const std::vector<double>& arguments) {
		const auto script = mScripts.find(id);
		const auto context = mContexts.find(id);
		if (script == mScripts.end() || context == mContexts.end()) {
			return false;
		}

		const sol::object fn = script->second[static_cast<int>(function)];
		if (fn.get_type() != sol::type::function) {
			// An objective without this function does nothing then (FinishLevelQuickly has no HandleEvent).
			return false;
		}

		sol::state_view state(mLua.GetState());
		const sol::object run = state["ObjectiveEngine"]["Run"];
		if (run.get_type() != sol::type::function) {
			return false;
		}

		// On a thread of its own, as each client objective has one: a script that waits goes on later.
		return mLua.CallCoroutine<void>(nullptr, run.as<sol::function>(), context->second, fn.as<sol::function>(), sol::as_args(arguments));
	}
}
