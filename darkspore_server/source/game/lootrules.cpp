
// Include
#include "lootrules.h"

#include "scriptsource.h"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <algorithm>
#include <cmath>
#include <format>

// Game
namespace Game {
	namespace {
		// GlobalDefinitions.lua lines 66-72.
		constexpr const char* objectiveStatus =
			"nObjectiveStatus = { InProgress = 0, Failed = 1, Bronze = 2, Silver = 3, Gold = 4 }";

		std::string PopError(lua_State* L) {
			const char* message = lua_tostring(L, -1);
			std::string text = message ? message : "(no message)";
			lua_pop(L, 1);
			return text;
		}

		void OpenLibrary(lua_State* L, lua_CFunction open, const char* name) {
			lua_pushcfunction(L, open);
			lua_pushstring(L, name);
			lua_call(L, 1, 0);
		}

		// Pushes nLootRules[index]; false (stack unchanged) when it is not a function.
		bool PushRule(lua_State* L, int index) {
			lua_getglobal(L, "nLootRules");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				return false;
			}
			lua_rawgeti(L, -1, index);
			lua_remove(L, -2);
			if (!lua_isfunction(L, -1)) {
				lua_pop(L, 1);
				return false;
			}
			return true;
		}

		uint32_t ToCount(lua_State* L, int index) {
			const double value = lua_tonumber(L, index);
			return value <= 0 ? 0u : static_cast<uint32_t>(value);
		}
	}

	LootRulesScript::~LootRulesScript() {
		if (mState) {
			lua_close(mState);
		}
	}

	std::expected<std::shared_ptr<LootRulesScript>, std::string> LootRulesScript::FromFile(const std::filesystem::path& path) {
		std::string chunk;
		try {
			chunk = ScriptSource::Read(path);
		} catch (const std::exception& e) {
			return std::unexpected(std::format("cannot read {}: {}", path.string(), e.what()));
		}
		if (chunk.empty()) {
			return std::unexpected(std::format("cannot read {}", path.string()));
		}
		return FromChunk(chunk, path.filename().string());
	}

	std::expected<std::shared_ptr<LootRulesScript>, std::string> LootRulesScript::FromChunk(const std::string& chunk, const std::string& name) {
		std::shared_ptr<LootRulesScript> script(new LootRulesScript());
		lua_State* L = luaL_newstate();
		if (!L) {
			return std::unexpected("no Lua state");
		}
		script->mState = L;
		OpenLibrary(L, luaopen_base, "");
		OpenLibrary(L, luaopen_math, LUA_MATHLIBNAME);

		if (luaL_dostring(L, objectiveStatus) != 0) {
			return std::unexpected("nObjectiveStatus: " + PopError(L));
		}
		if (luaL_loadbuffer(L, chunk.data(), chunk.size(), name.c_str()) != 0) {
			return std::unexpected(std::format("{} does not load: {}", name, PopError(L)));
		}
		if (lua_pcall(L, 0, 0, 0) != 0) {
			return std::unexpected(std::format("{} fails to run: {}", name, PopError(L)));
		}
		if (!PushRule(L, 1)) {
			return std::unexpected(std::format("{} defines no nLootRules[1]", name));
		}
		lua_pop(L, 1);
		return script;
	}

	std::expected<LootChances, std::string> LootRulesScript::Chances(uint32_t planets, uint32_t tier, const LootMedals& medals, bool bonus, double lootFind) const {
		if (planets < 1) {
			return std::unexpected("planets < 1 (nLootRules[1] divides by it)");
		}
		std::lock_guard lock(mMutex);
		lua_State* L = mState;
		if (!PushRule(L, 1)) {
			return std::unexpected("no nLootRules[1]");
		}
		lua_pushnumber(L, planets);
		lua_pushnumber(L, tier);
		lua_pushnumber(L, medals.gold);
		lua_pushnumber(L, medals.silver);
		lua_pushnumber(L, medals.bronze);
		lua_pushnumber(L, medals.none);
		lua_pushboolean(L, bonus ? 1 : 0);
		lua_pushnumber(L, lootFind);
		if (lua_pcall(L, 8, 3, 0) != 0) {
			return std::unexpected("nLootRules[1]: " + PopError(L));
		}
		if (!lua_isnumber(L, -3) || !lua_isnumber(L, -2) || !lua_isnumber(L, -1)) {
			lua_pop(L, 3);
			return std::unexpected("nLootRules[1] did not return three numbers");
		}
		LootChances chances;
		chances.slots = ToCount(L, -3);
		chances.rareChance = ToCount(L, -2);
		chances.epicChance = ToCount(L, -1);
		lua_pop(L, 3);
		return chances;
	}

	std::expected<int32_t, std::string> LootRulesScript::OverallMedal(const LootMedals& medals) const {
		std::lock_guard lock(mMutex);
		lua_State* L = mState;
		if (!PushRule(L, 2)) {
			return std::unexpected("no nLootRules[2]");
		}
		lua_pushnumber(L, medals.gold);
		lua_pushnumber(L, medals.silver);
		lua_pushnumber(L, medals.bronze);
		lua_pushnumber(L, medals.none);
		if (lua_pcall(L, 4, 1, 0) != 0) {
			return std::unexpected("nLootRules[2]: " + PopError(L));
		}
		if (!lua_isnumber(L, -1)) {
			lua_pop(L, 1);
			return std::unexpected("nLootRules[2] did not return a number");
		}
		const auto medal = static_cast<int32_t>(lua_tonumber(L, -1));
		lua_pop(L, 1);
		return medal;
	}

	LootChances LootRulesExpected(uint32_t planets, uint32_t tier, const LootMedals& medals, bool bonus, double lootFind) {
		// nLootRules.EpicChance (Lua index 1..18), the multipliers 6/3/1/0, ChainBonusPerAdditionalPlanet 4.
		static constexpr double epic[] = { 0, 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 21, 22, 24, 26, 28, 30 };
		const auto roundHalfUp = [](double x) {
			const double low = std::floor(x);
			return x - low >= 0.5 ? std::ceil(x) : low;
		};
		LootChances chances;
		if (planets < 1) {
			return chances;
		}
		chances.slots = std::min<uint32_t>(planets, 4);
		double chance = (medals.gold * 6.0 + medals.silver * 3.0 + medals.bronze * 1.0 + medals.none * 0.0) / planets;
		chance = std::min(chance * (lootFind + 1), 100.0);
		chance += 4.0 * (planets - 1.0);
		if (bonus) {
			chance *= 1.5;
		}
		chance = roundHalfUp(chance);
		const double epicFactor = (tier >= 1 && tier <= 18) ? epic[tier - 1] : 0.0;
		double epicChance = roundHalfUp(chance * epicFactor / 100.0);
		chances.rareChance = static_cast<uint32_t>(std::min(chance, 100.0));
		chances.epicChance = static_cast<uint32_t>(std::min(epicChance, 100.0));
		return chances;
	}
}
