
#ifndef _GAME_LOOTRULES_HEADER
#define _GAME_LOOTRULES_HEADER

// Include
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

struct lua_State;

// Game
namespace Game {
	// What nLootRules[1] returns: the item slots, the rare (Rarified) and the epic (Purified) chance in %.
	struct LootChances {
		uint32_t slots = 0;
		uint32_t rareChance = 0;
		uint32_t epicChance = 0;

		bool operator==(const LootChances&) const = default;
	};

	// The medal input: counts over the chain so far, per player.
	struct LootMedals {
		uint32_t gold = 0;
		uint32_t silver = 0;
		uint32_t bronze = 0;
		uint32_t none = 0;
	};

	// LootRulesScript
	// The game's own serverdata/lua/LootRules.lua, run in a Lua state of its own with only the base and
	// math libraries. GlobalDefinitions.lua is not loaded (its first line needs nUtil); the wrapper
	// defines the one table LootRules reads, nObjectiveStatus, with GlobalDefinitions' values
	// (InProgress 0, Failed 1, Bronze 2, Silver 3, Gold 4).
	class LootRulesScript {
		public:
			~LootRulesScript();
			LootRulesScript(const LootRulesScript&) = delete;
			LootRulesScript& operator=(const LootRulesScript&) = delete;

			// From the game's compiled file (converted by ScriptSource) or from source/bytecode text.
			static std::expected<std::shared_ptr<LootRulesScript>, std::string> FromFile(const std::filesystem::path& path);
			static std::expected<std::shared_ptr<LootRulesScript>, std::string> FromChunk(const std::string& chunk, const std::string& name);

			// nLootRules[1](planets, tier, gold, silver, bronze, noMedal, bonus, lootFind). planets < 1 is
			// refused without calling the chunk (it divides by planets).
			std::expected<LootChances, std::string> Chances(uint32_t planets, uint32_t tier, const LootMedals& medals, bool bonus, double lootFind) const;
			// nLootRules[2](gold, silver, bronze, noMedal): the overall medal as an nObjectiveStatus value.
			std::expected<int32_t, std::string> OverallMedal(const LootMedals& medals) const;

		private:
			LootRulesScript() = default;

			lua_State* mState = nullptr;
			mutable std::mutex mMutex;
	};

	// An independent C++ copy of nLootRules[1]'s arithmetic (in double), for the self-checks' expected
	// values. The server itself always runs the game's script.
	LootChances LootRulesExpected(uint32_t planets, uint32_t tier, const LootMedals& medals, bool bonus, double lootFind);
}

#endif
