// Include
#include "luaevents.h"

#include <atomic>

// Game
namespace Game {
	uint64_t NextLuaEventGeneration() {
		static std::atomic<uint64_t> next { 1 };
		return next++;
	}
}
