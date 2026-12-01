
#ifndef _GAME_LOOTDATA_HEADER
#define _GAME_LOOTDATA_HEADER

// Include
#include "crystaldrops.h"
#include "lootcatalog.h"
#include "lootpreferences.h"

#include <memory>
#include <string>

// Game
namespace Game {
	class LootRulesScript;

	// LootTables
	// The loot data, loaded once at server start (and by --check-scripts) through LoadAtStartup: the
	// client's loot records, LootPreferences and the game's LootRules.lua. Nothing loads on the game
	// thread; until the load is done (or when it failed) Get() gives an empty set, whose Status() says
	// why.
	class LootTables {
		public:
			LootCatalog catalog;
			LootPreferences preferences;
			CrystalTuning crystals;
			std::shared_ptr<const LootRulesScript> rules;
			std::string status = "not loaded";

			bool Usable() const { return !catalog.Empty() && preferences.Loaded(); }

			// Loads, publishes and logs one "LOOT" line with the counts or the reason. Never throws.
			static void LoadAtStartup();
			// What LoadAtStartup published (an empty set before it ran).
			static std::shared_ptr<const LootTables> Get();
			// For tests and checks: publishes the given set.
			static void SetForCheck(std::shared_ptr<const LootTables> data);

			// The data/ paths LoadAtStartup reads.
			static std::string PackagePath();
			static constexpr const char* preferencesPath = "data/serverdata/lootpreferences/lootpreferences1.LootPreferences.xml";
			static constexpr const char* rulesPath = "data/serverdata/lua/LootRules.lua";
			static constexpr const char* crystalTuningPath = "data/serverdata/crystaltuning/CrystalTuning.CrystalTuning.xml";
	};
}

#endif
