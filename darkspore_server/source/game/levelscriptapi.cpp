// Include
#include "conditionregistry.h"
#include "config.h"
#include "instance.h"
#include "levelobjectives.h"
#include "lua.h"
#include "noun.h"
#include "object.h"
#include "objectmanager.h"

#include "utils/functions.h"

#include <cmath>
#include <string>

// The game's scripts for a level's objectives and its end, and the engine functions they call
// (nObjective, nGameSimulator.LevelComplete, nGameDirector's boss and kill percent). As scriptapi.cpp,
// this only translates: the rules are in ObjectiveSystem, LevelObjectives, LevelExit and Instance.
namespace {
	constexpr const char* levelApi = R"lua(
		nObjective = nObjective or {}

		-- The objective whose function runs on this thread (the client's 0x8ef490), from the context
		-- LevelObjectives gave it.
		local function currentObjective()
			local context = CastContext.Get()
			return context and context.objectiveId or nil
		end

		-- The client reads send and show with lua_toboolean.
		local function truth(value)
			return value ~= nil and value ~= false
		end

		-- LevelObjectives runs each objective function here, in that objective's context. The result
		-- stays in the context for ObjectiveStatus.
		ObjectiveEngine.Run = function(context, fn, ...)
			CastContext.Set(context)
			context.result = fn(...)
		end

		-- An objective's private table is nil until it makes one (nThreadData.GetPrivateTable, 0x9ff350, as
		-- for every script); the obelisk objectives count their obelisks only then.

		function nObjective.RegisterObjective(name, objective)
			ObjectiveEngine.Register(name, objective)
		end

		-- Int, float and GUID data are kinds 0, 1 and 2.
		local function setter(kind)
			return function(player, slot, value, send, show)
				local id = currentObjective()
				if id then
					ObjectiveEngine.SetData(kind, id, player, slot, value, truth(send), truth(show))
				end
			end
		end

		local function setterFromSPID(kind)
			return function(objectiveId, player, slot, value, send, show)
				ObjectiveEngine.SetData(kind, objectiveId, player, slot, value, truth(send), truth(show))
			end
		end

		local function getter(kind)
			return function(player, slot)
				local id = currentObjective()
				if not id then
					return 0
				end
				return ObjectiveEngine.GetData(kind, id, player, slot)
			end
		end

		nObjective.SetObjectiveIntData = setter(0)
		nObjective.SetObjectiveFloatData = setter(1)
		nObjective.SetObjectiveGUIDData = setter(2)
		nObjective.SetObjectiveIntDataFromSPID = setterFromSPID(0)
		nObjective.SetObjectiveFloatDataFromSPID = setterFromSPID(1)
		nObjective.SetObjectiveGUIDDataFromSPID = setterFromSPID(2)
		nObjective.GetObjectiveIntData = getter(0)
		nObjective.GetObjectiveFloatData = getter(1)
		nObjective.GetObjectiveGUIDData = getter(2)

		function nObjective.CreateObjectiveEvent(eventType)
			return ObjectiveEngine.CreateEvent(eventType)
		end

		function nObjective.SendObjectiveEvent(eventId)
			ObjectiveEngine.SendEvent(eventId)
		end

		function nObjective.DestroyObjectiveEvent(eventId)
			ObjectiveEngine.DestroyEvent(eventId)
		end

		local function eventSetter(kind)
			return function(eventId, slot, value)
				ObjectiveEngine.SetEventData(kind, eventId, slot, value)
			end
		end

		local function eventGetter(kind)
			return function(eventId, slot)
				return ObjectiveEngine.GetEventData(kind, eventId, slot)
			end
		end

		nObjective.SetObjectiveEventIntData = eventSetter(0)
		nObjective.SetObjectiveEventFloatData = eventSetter(1)
		nObjective.SetObjectiveEventGUIDData = eventSetter(2)
		nObjective.GetObjectiveEventIntData = eventGetter(0)
		nObjective.GetObjectiveEventFloatData = eventGetter(1)
		nObjective.GetObjectiveEventGUIDData = eventGetter(2)

		-- The count the objective manager keeps (+0x2280, 0xa1ed10). INFERRED: destructibles placed at
		-- level load; the server places none yet.
		function nObjective.GetRegisteredDestructibles()
			return ObjectiveEngine.RegisteredDestructibles()
		end

		-- Calls fn in that objective's context (0xa06d90; the quest crystal pickup uses it), as
		-- nModifier.CallFunctionInContext does for a modifier.
		local function finishInContext(previous, ...)
			CastContext.Set(previous)
			return ...
		end

		function nObjective.CallFunctionInContext(objectiveId, callback, ...)
			local context = ObjectiveEngine.Context(objectiveId)
			if context == nil or type(callback) ~= "function" then
				return
			end
			local previous = CastContext.Get()
			CastContext.Set(context)
			return finishInContext(previous, callback(...))
		end
	)lua";

	// lua_tonumber: a number, or a string that reads as one, else 0.
	double LuaNumber(const sol::object& value) {
		switch (value.get_type()) {
			case sol::type::number:
				return value.as<double>();
			case sol::type::string: {
				const auto text = value.as<std::string>();
				char* end = nullptr;
				const double number = std::strtod(text.c_str(), &end);
				return end != text.c_str() ? number : 0.0;
			}
			default:
				return 0.0;
		}
	}

	bool LuaTruth(const sol::object& value) {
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

	// An id as a script hands it over: a number, anything else is none.
	uint32_t LuaId(const sol::object& value) {
		if (value.get_type() != sol::type::number) {
			return 0;
		}
		const double number = value.as<double>();
		return std::isfinite(number) ? static_cast<uint32_t>(static_cast<int64_t>(number)) : 0u;
	}
}

// Game
namespace Game {
	void Lua::RegisterLevelScriptApi() {
		using DataKind = LevelObjectives::DataKind;
		const auto kindOf = [](uint32_t kind) {
			return kind == 1 ? DataKind::Float : (kind == 2 ? DataKind::GUID : DataKind::Int);
		};

		sol::table engine = mState.create_named_table("ObjectiveEngine");
		engine["Register"] = [this](sol::object name, sol::object script) {
			auto* objectives = mGame.GetLevelObjectives();
			if (objectives && name.get_type() == sol::type::string && script.get_type() == sol::type::table) {
				objectives->Register(name.as<std::string>(), script.as<sol::table>());
			}
		};
		engine["SetData"] = [this, kindOf](uint32_t kind, sol::object id, sol::object player, sol::object slot, sol::object value, sol::object send, sol::object show) {
			if (auto* objectives = mGame.GetLevelObjectives()) {
				objectives->SetData(kindOf(kind), LuaId(id), LuaNumber(player), LuaNumber(slot), LuaNumber(value), LuaTruth(send), LuaTruth(show));
			}
		};
		engine["GetData"] = [this](uint32_t kind, sol::object id, sol::object player, sol::object slot) -> double {
			const auto* objectives = mGame.GetLevelObjectives();
			if (!objectives) {
				return 0.0;
			}
			const auto& system = objectives->GetSystem();
			switch (kind) {
				case 1: return system.GetFloat(LuaId(id), LuaNumber(player), LuaNumber(slot));
				case 2: return system.GetGUID(LuaId(id), LuaNumber(player), LuaNumber(slot));
				default: return system.GetInt(LuaId(id), LuaNumber(player), LuaNumber(slot));
			}
		};
		engine["CreateEvent"] = [this](sol::object type) -> uint32_t {
			auto* objectives = mGame.GetLevelObjectives();
			return objectives ? objectives->GetSystem().CreateEvent(LuaId(type)) : 0u;
		};
		engine["SendEvent"] = [this](sol::object eventId) {
			if (auto* objectives = mGame.GetLevelObjectives()) {
				objectives->SendEvent(LuaId(eventId));
			}
		};
		engine["DestroyEvent"] = [this](sol::object eventId) {
			if (auto* objectives = mGame.GetLevelObjectives()) {
				objectives->GetSystem().DestroyEvent(LuaId(eventId));
			}
		};
		engine["SetEventData"] = [this](uint32_t kind, sol::object eventId, sol::object slot, sol::object value) {
			auto* objectives = mGame.GetLevelObjectives();
			if (!objectives) {
				return;
			}
			auto& system = objectives->GetSystem();
			switch (kind) {
				case 1: system.SetEventFloat(LuaId(eventId), LuaNumber(slot), static_cast<float>(LuaNumber(value))); break;
				case 2: system.SetEventGUID(LuaId(eventId), LuaNumber(slot), LuaId(value)); break;
				default: system.SetEventInt(LuaId(eventId), LuaNumber(slot), LuaNumber(value)); break;
			}
		};
		engine["GetEventData"] = [this](uint32_t kind, sol::object eventId, sol::object slot) -> double {
			const auto* objectives = mGame.GetLevelObjectives();
			if (!objectives) {
				return 0.0;
			}
			const auto& system = objectives->GetSystem();
			switch (kind) {
				case 1: return system.GetEventFloat(LuaId(eventId), LuaNumber(slot));
				case 2: return system.GetEventGUID(LuaId(eventId), LuaNumber(slot));
				default: return system.GetEventInt(LuaId(eventId), LuaNumber(slot));
			}
		};
		engine["Context"] = [this](sol::this_state L, sol::object id) -> sol::object {
			const auto* objectives = mGame.GetLevelObjectives();
			return objectives ? objectives->GetContext(LuaId(id), L) : sol::make_object(L, sol::lua_nil);
		};
		// The level's breakable machines that still stand (LEVEL_BREAKABLES), as DestroyAllDestructables
		// counts them at its Init. INFERRED: the native count's own rule (which nouns register) was not
		// read; these are the objects whose deaths the objective counts (NPC type Destructible, a marker id:
		// Instance::CountObjectiveDestructibles).
		engine["RegisteredDestructibles"] = [this] {
			return static_cast<int>(mGame.CountObjectiveDestructibles());
		};

		// Seconds of objective time (0xa05bc0: simulator+0x10, u64 ms, times 0.001).
		sol::table simulator = mState["nGameSimulator"];
		simulator["GetGameObjectiveCompletionTime"] = [this] {
			return static_cast<double>(mGame.GetObjectiveTimeMs()) * 0.001;
		};
		// Only the server ever had it (it is not in the client's table at 0xa0c700).
		simulator["LevelComplete"] = [this] {
			mGame.CompleteLevel();
		};

		sol::table director = mState["nGameDirector"].get_or_create<sol::table>();
		director["GetKillPercent"] = [this] {
			return mGame.GetKillTally().GetKillFraction();
		};
		director["IsBossDead"] = [this] {
			return mGame.GetBoss().IsBossDead();
		};
		director["SetBossId"] = [this](sol::object id) {
			mGame.SetBossId(LuaId(id));
		};

		// The interactables whose ability is this one, used or not (0xa07e70); with no ability, all.
		sol::table objectManager = mState["nObjectManager"];
		objectManager["GetNumInteractableObjects"] = [this](sol::object ability) -> uint32_t {
			const bool any = ability.get_type() == sol::type::none || ability.get_type() == sol::type::lua_nil;
			const auto abilityId = ability.get_type() == sol::type::string ? utils::hash_id(ability.as<std::string>()) : LuaId(ability);
			uint32_t count = 0;
			for (const auto& object : mGame.GetObjectManager().GetActiveObjects()) {
				const auto& interactable = object->GetInteractableData();
				if (interactable && !object->IsMarkedForDeletion() && (any || interactable->GetAbility() == abilityId)) {
					++count;
				}
			}
			return count;
		};

		const auto objectOf = [this](const sol::object& id) {
			return mGame.GetObjectManager().Get(LuaId(id));
		};
		sol::table gameObject = mState["nGameObject"];
		// By id, as scripts call them (0xa03530, 0xa03500); the Object methods of the same name want an object.
		gameObject["HasInteractableUsesLeft"] = [objectOf](sol::object id) {
			const auto object = objectOf(id);
			return object && object->HasInteractableUsesLeft();
		};
		gameObject["IncrementNumTimesUsed"] = [objectOf](sol::object id) {
			const auto object = objectOf(id);
			auto* interactable = object ? object->GetInteractableData().get() : nullptr;
			if (interactable) {
				interactable->SetTimesUsed(interactable->GetTimesUsed() + 1);
			}
		};
		// A string: the marker id in base 10 (0xa08100), nothing for no object. DestroyAll compares it
		// with 0, which in Lua a string never equals.
		gameObject["GetMarkerID"] = [objectOf](sol::this_state L, sol::object id) -> sol::object {
			const auto object = objectOf(id);
			if (!object) {
				return sol::make_object(L, sol::lua_nil);
			}
			return sol::make_object(L, std::to_string(object->GetMarkerId()));
		};
		gameObject["UndeployPlayerObject"] = [this, objectOf](sol::object id) {
			mGame.UndeployHero(objectOf(id));
		};
		// DropStuffForObject(object, agent, nDropTypes): what the object drops for the agent (the
		// obelisks' loot and orbs). nDropTypes has the server's DropType bits.
		gameObject["DropStuffForObject"] = [this, objectOf](sol::object id, sol::object agentId, sol::object types) {
			const auto object = objectOf(id);
			const auto agent = objectOf(agentId);
			// 0x9ce8d0: nothing for an object marked by MarkCantDropLoot.
			if (object && agent && object->CanDropLoot()) {
				mGame.DropLoot(object, agent, static_cast<DropType>(LuaId(types)));
			}
		};

		sol::table player = mState["nPlayer"].get_or_create<sol::table>();
		player["PickUpResurrectOrb"] = [this](sol::object orbId) {
			return mGame.PickUpResurrectOrb(LuaId(orbId));
		};

		SetExitOpensOnBossDeath(Config::GetBool(ConfigKey::CONFIG_EXIT_CIRCLE));

		LoadBuffer(levelApi);
	}

	void Lua::SetExitOpensOnBossDeath(bool open) {
		// Condition_BossDead.lua always gives false (nCondition_BossDead[1] returns false), so the
		// level's exit never opens. Only with EXIT_CIRCLE on does the engine answer it from the
		// director's boss flag instead (EngineConditions, INFERRED).
		if (!open) {
			mConditions->RemoveOverride("BossDead");
			return;
		}
		mConditions->Override("BossDead", [this](uint32_t) {
			return mGame.GetBoss().IsBossDead();
		});
	}
}
