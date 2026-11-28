
// Include
#include "game/bindingdestructors.h"

#include <doctest/doctest.h>

// Lua 5.1's own headers (its src has no lua.hpp; a system one would be another version).
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <string>

namespace {
	int Nothing(lua_State*) {
		return 0;
	}

	// A C function holding one userdata of this size under the named metatable, as sol2 binds a lambda.
	void Bind(lua_State* L, const char* table, const char* name, size_t size, const char* metatable) {
		lua_getglobal(L, table);
		lua_pushnil(L);
		lua_newuserdata(L, size);
		luaL_newmetatable(L, metatable);
		lua_setmetatable(L, -2);
		lua_pushcclosure(L, &Nothing, 2);
		lua_setfield(L, -2, name);
		lua_pop(L, 1);
	}

	struct State {
		State() : L(luaL_newstate()) {
			lua_newtable(L);
			lua_setglobal(L, "ScriptGaps");
			lua_pushvalue(L, LUA_GLOBALSINDEX);
			lua_setglobal(L, "_G");
		}
		~State() { lua_close(L); }
		lua_State* L;
	};
}

TEST_CASE("bindings of different sizes under one metatable are reported") {
	State state;
	Bind(state.L, "ScriptGaps", "Record", 39, "RegisterGameScriptApi()::<lambda(const std::string&)>");
	Bind(state.L, "_G", "ScriptTrace", 15, "RegisterGameScriptApi()::<lambda(const std::string&)>");

	const auto clashes = Game::SharedBindingDestructors(state.L);
	REQUIRE(clashes.size() == 1);
	CHECK(Game::DescribeBindings(clashes[0]) == "ScriptGaps.Record 39, ScriptTrace 15");
}

TEST_CASE("bindings that hold the same bytes may share a metatable") {
	State state;
	Bind(state.L, "ScriptGaps", "Record", 15, "RegisterGameScriptApi()::<lambda(const std::string&)>");
	Bind(state.L, "_G", "ScriptTrace", 15, "RegisterGameScriptApi()::<lambda(const std::string&)>");
	Bind(state.L, "_G", "Other", 39, "RegisterGameScriptApi()::<lambda(unsigned int)>");

	CHECK(Game::SharedBindingDestructors(state.L).empty());
}
