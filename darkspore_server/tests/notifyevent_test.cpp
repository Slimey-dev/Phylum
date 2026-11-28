// Include
#include "game/notifyevent.h"

#include <doctest/doctest.h>

// Lua 5.1's own headers (its src has no lua.hpp; a system one would be another version).
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <string>

namespace {
	// A script's table, as the game scripts build them, on top of the stack.
	struct Table {
		lua_State* L = luaL_newstate();

		explicit Table(const std::string& code) {
			REQUIRE(luaL_dostring(L, ("return " + code).c_str()) == 0);
		}

		~Table() {
			lua_close(L);
		}
	};
}

TEST_CASE("Zeta Beam's beam table reads as one event with no effect slot") {
	// ability_tech_random.lua: {asset = beamEffect, objectId = agent, targetPoint = {x, y, z}}, beamEffect
	// being cyber_randomAbility_1.ServerEventDef (0x53f51a6a).
	Table table("{asset = 1408572010, objectId = 2, targetPoint = {1, 2, 3}}");
	const auto event = Game::ReadNotifyTable(table.L, -1);
	CHECK(event.asset == 0x53f51a6a);
	CHECK(event.objectId == 2);
	CHECK(event.targetPoint == glm::vec3(1.f, 2.f, 3.f));
	CHECK(event.objectFxIndex == 0);
	CHECK_FALSE(event.forceAttach);
	CHECK(event.Sends());
	// The table is still there, and nothing else.
	CHECK(lua_gettop(table.L) == 1);
	CHECK(lua_istable(table.L, -1));
}

TEST_CASE("keys match in any case, as the client hashes them lower-cased") {
	// modifier_lightningrogue_support.lua's objectID / secondaryObjectID, template_ability_melee.lua's
	// bCritical, the swarm scripts' simpleSwarmEffectID.
	Table table("{asset = 1, objectID = 2, secondaryObjectID = 3, AttackerId = 4, bForceAttach = true, bCritical = true,"
		" simpleSwarmEffectID = 7, bRemove = true, bHardStop = true, textValue = -5, clientEventID = 9, objectFxIndex = 3}");
	const auto event = Game::ReadNotifyTable(table.L, 1);
	CHECK(event.asset == 1);
	CHECK(event.objectId == 2);
	CHECK(event.secondaryObjectId == 3);
	CHECK(event.attackerId == 4);
	CHECK(event.forceAttach);
	CHECK(event.critical);
	CHECK(event.simpleSwarmEffectId == 7);
	CHECK(event.remove);
	CHECK(event.hardStop);
	CHECK(event.textValue == -5);
	CHECK(event.clientEventId == 9);
	CHECK(event.objectFxIndex == 3);
}

TEST_CASE("ids past 2^31 keep their bits, and keys that name no field are skipped") {
	Table table("{asset = 3424520656, objectId = 5, facingX = 1, facingY = 2, [1] = 8, facing = {0, 1, 0}, position = {4, 5}}");
	const auto event = Game::ReadNotifyTable(table.L, -1);
	CHECK(event.asset == 0xcc1e09d0);
	CHECK(event.objectId == 5);
	CHECK(event.facing == glm::vec3(0.f, 1.f, 0.f));
	// Two numbers are no point.
	CHECK(event.position == glm::vec3(0.f));
}

TEST_CASE("an event sends with an asset, a swarm effect or a client event, as 0xa11560 checks") {
	Table none("{objectId = 2, targetPoint = {1, 2, 3}}");
	CHECK_FALSE(Game::ReadNotifyTable(none.L, -1).Sends());

	// template_modifier_cage.lua: {clientEventID = PlayerTrapped, objectId = agent}.
	Table cage("{clientEventID = 1871188690, objectId = 2}");
	const auto trapped = Game::ReadNotifyTable(cage.L, -1);
	CHECK(trapped.Sends());
	CHECK(trapped.clientEventId == 0x6F8812D2);

	Table swarm("{simpleSwarmEffectID = 7}");
	CHECK(Game::ReadNotifyTable(swarm.L, -1).Sends());
}

TEST_CASE("an id the reader cannot read itself goes to the id reader") {
	Table table("{asset = 1}");
	lua_newuserdata(table.L, 4);
	lua_setfield(table.L, -2, "objectId");

	Game::NotifyReaders readers;
	readers.id = [](lua_State* L, int index) -> std::optional<uint32_t> {
		return lua_type(L, index) == LUA_TUSERDATA ? std::optional<uint32_t>(9) : std::nullopt;
	};
	CHECK(Game::ReadNotifyTable(table.L, -1, readers).objectId == 9);
	CHECK(Game::ReadNotifyTable(table.L, -1).objectId == 0);
	CHECK(lua_gettop(table.L) == 1);
}

TEST_CASE("anything but a table reads as no event") {
	Table table("nil");
	CHECK_FALSE(Game::ReadNotifyTable(table.L, -1).Sends());
}
