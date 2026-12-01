// Include
#include "enginemodifier.h"

#include "lua.h"

#include "utils/functions.h"

#include <string>

// Game
namespace Game {
	uint32_t RequestEngineModifier(Lua& lua, uint32_t agentId, uint32_t guid, int32_t rank, const std::vector<float>& properties) {
		if (agentId == 0 || guid == 0) {
			return 0;
		}

		// The Lua side knows which names are modifiers, and requests it the way scripts do.
		sol::state_view state(lua.GetState());
		sol::protected_function request = state["ModifierApi"]["Request"];
		sol::protected_function_result result = request(agentId, guid, rank, sol::as_args(properties));
		if (!result.valid()) {
			sol::error error = result;
			lua.Trace("ERROR engine-modifier agent=" + std::to_string(agentId) + " guid=" + std::to_string(guid) + " " + error.what());
			return 0;
		}
		return result.get<uint32_t>();
	}

	void EndEngineModifier(Lua& lua, uint32_t modifierId) {
		if (modifierId == 0) {
			return;
		}
		sol::state_view state(lua.GetState());
		sol::protected_function end = state["nModifier"]["MarkForDelete"];
		sol::protected_function_result result = end(modifierId);
		if (!result.valid()) {
			sol::error error = result;
			lua.Trace("ERROR engine-modifier end id=" + std::to_string(modifierId) + " " + error.what());
		}
	}

	uint32_t RequestEngineModifier(Lua& lua, uint32_t agentId, std::string_view modifierName, int32_t rank, const std::vector<float>& properties) {
		// Modifiers are registered by the hash of their name (nModifier.RegisterModifier, nUtil.SPID).
		return RequestEngineModifier(lua, agentId, utils::hash_id(std::string(modifierName)), rank, properties);
	}
}
