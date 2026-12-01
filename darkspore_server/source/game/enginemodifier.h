#ifndef _GAME_ENGINEMODIFIER_HEADER
#define _GAME_ENGINEMODIFIER_HEADER

// Include
#include <cstdint>
#include <string_view>
#include <vector>

// Game
namespace Game {
	class Lua;

	// Requests a modifier on an agent the way the client's engine does through 0x9e16c0, outside any
	// script's cast: a horde gate's HordeGateTeleporter (0xa1c670) and a captain's
	// CaptainCreateModifier (0xa17560). properties are the request's float properties, which the
	// modifier reads with nModifier.GetFloatProperty from 0. Returns the modifier's id, or 0 when it
	// is not a registered modifier or refused.
	uint32_t RequestEngineModifier(Lua& lua, uint32_t agentId, uint32_t guid, int32_t rank = 1, const std::vector<float>& properties = {});
	uint32_t RequestEngineModifier(Lua& lua, uint32_t agentId, std::string_view modifierName, int32_t rank = 1, const std::vector<float>& properties = {});
	// Ends a modifier by its id, as a script's nModifier.MarkForDelete(id); one that is gone is left alone.
	void EndEngineModifier(Lua& lua, uint32_t modifierId);
}

#endif
