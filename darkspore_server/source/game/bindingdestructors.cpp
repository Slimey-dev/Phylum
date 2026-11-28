
// Include
#include "bindingdestructors.h"

// Lua 5.1's own headers (its src has no lua.hpp; a system one would be another version).
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <algorithm>
#include <string>
#include <map>
#include <set>

// Game
namespace Game {
	namespace {
		// Each full userdata an upvalue of a C function holds, by the metatable it carries.
		void CollectFunction(lua_State* L, const std::string& name, std::set<const void*>& seen,
			std::map<const void*, std::vector<BindingState>>& byMetatable) {
			// The function is on top of the stack.
			for (int i = 1; lua_getupvalue(L, -1, i) != nullptr; ++i) {
				if (lua_type(L, -1) == LUA_TUSERDATA && seen.insert(lua_touserdata(L, -1)).second && lua_getmetatable(L, -1)) {
					const void* metatable = lua_topointer(L, -1);
					lua_pop(L, 1);
					byMetatable[metatable].push_back({ name, lua_objlen(L, -1) });
				}
				lua_pop(L, 1);
			}
		}

		// The C functions of the table on top of the stack; with depth 1, also those of its tables.
		void CollectTable(lua_State* L, const std::string& prefix, int depth, std::set<const void*>& tables,
			std::set<const void*>& seen, std::map<const void*, std::vector<BindingState>>& byMetatable) {
			if (!tables.insert(lua_topointer(L, -1)).second) {
				return;
			}
			lua_pushnil(L);
			while (lua_next(L, -2) != 0) {
				// key at -2, value at -1
				if (lua_type(L, -2) == LUA_TSTRING) {
					const std::string name = prefix + lua_tostring(L, -2);
					if (lua_iscfunction(L, -1)) {
						CollectFunction(L, name, seen, byMetatable);
					} else if (depth > 0 && lua_istable(L, -1)) {
						CollectTable(L, name + ".", depth - 1, tables, seen, byMetatable);
					}
				}
				lua_pop(L, 1);
			}
		}
	}

	std::vector<std::vector<BindingState>> SharedBindingDestructors(lua_State* L) {
		std::set<const void*> tables;
		std::set<const void*> seen;
		std::map<const void*, std::vector<BindingState>> byMetatable;

		const int top = lua_gettop(L);
		lua_pushvalue(L, LUA_GLOBALSINDEX);
		CollectTable(L, "", 1, tables, seen, byMetatable);
		lua_settop(L, top);

		std::vector<std::vector<BindingState>> clashes;
		for (auto& [_, group] : byMetatable) {
			const auto [smallest, largest] = std::minmax_element(group.begin(), group.end(),
				[](const BindingState& a, const BindingState& b) { return a.size < b.size; });
			if (smallest->size != largest->size) {
				std::sort(group.begin(), group.end(), [](const BindingState& a, const BindingState& b) { return a.name < b.name; });
				clashes.push_back(std::move(group));
			}
		}
		std::sort(clashes.begin(), clashes.end(), [](const auto& a, const auto& b) { return a.front().name < b.front().name; });
		return clashes;
	}

	std::string DescribeBindings(const std::vector<BindingState>& group) {
		std::string text;
		for (const auto& binding : group) {
			text += (text.empty() ? "" : ", ") + binding.name + " " + std::to_string(binding.size);
		}
		return text;
	}
}
