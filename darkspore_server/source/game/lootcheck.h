
#ifndef _GAME_LOOTCHECK_HEADER
#define _GAME_LOOTCHECK_HEADER

// Include
#include <functional>
#include <string>

// Game
namespace Game {
	// LootCheck
	// The loot self-checks of --check-scripts that need no level (docs/loot.md): the loaded data against
	// the game's files, and the rules against hand-worked values. ModifierCheck calls them and owns the
	// report; the cash-out checks that need a finished level live in modifiercheck.cpp.
	namespace LootCheck {
		using ReportFn = std::function<void(const char* name, bool good, const std::string& details)>;

		void RunDataChecks(const ReportFn& report);
	}
}

#endif
