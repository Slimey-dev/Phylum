
// Include
#include "utils/functions.h"

#include <doctest/doctest.h>

// Lua 5.1's own headers (its src has no lua.hpp; a system one would be another version).
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <array>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <thread>

namespace {
	std::array<uint32_t, 10> Rolls() {
		std::array<uint32_t, 10> rolls {};
		for (auto& roll : rolls) {
			roll = utils::random::get<uint32_t>(0, 1000000);
		}
		return rolls;
	}
}

TEST_CASE("a seed replays its rolls") {
	utils::random::seed(7);
	const auto first = Rolls();
	utils::random::seed(7);
	CHECK(Rolls() == first);
	CHECK(utils::random::current_seed() == 7);

	utils::random::seed(8);
	CHECK(Rolls() != first);
	utils::random::seed(std::mt19937::default_seed);
}

TEST_CASE("a thread with no stream rolls from the process seed") {
	utils::random::seed(7);
	const auto here = utils::random::get<uint32_t>(0, 1000000);
	uint32_t there = 0;
	std::thread([&there] { there = utils::random::get<uint32_t>(0, 1000000); }).join();
	CHECK(there == here);

	// A thread that rolled before the seed changed starts again from the new one.
	utils::random::seed(9);
	const auto nine = utils::random::get<uint32_t>(0, 1000000);
	std::thread([&there] { there = utils::random::get<uint32_t>(0, 1000000); }).join();
	CHECK(there == nine);
	utils::random::seed(std::mt19937::default_seed);
}

namespace {
	// Two games, one after the other, each on its own thread as RakNet::Server runs them.
	std::array<std::array<uint32_t, 10>, 2> TwoGames(std::array<uint32_t, 2>& streams) {
		std::array<std::array<uint32_t, 10>, 2> games {};
		for (size_t i = 0; i < games.size(); ++i) {
			std::thread([&games, &streams, i] {
				streams[i] = utils::random::use_new_stream();
				games[i] = Rolls();
			}).join();
		}
		return games;
	}
}

TEST_CASE("each game thread rolls its own stream, and a seed replays them") {
	utils::random::seed(7);
	const auto plain = Rolls();

	std::array<uint32_t, 2> streams {};
	const auto first = TwoGames(streams);
	CHECK(streams == std::array<uint32_t, 2> { 1, 2 });
	// The second game does not roll the first game's crits and damage again.
	CHECK(first[0] != first[1]);
	CHECK(first[0] != plain);

	// The same seed plays the same games again.
	utils::random::seed(7);
	CHECK(TwoGames(streams) == first);
	CHECK(streams == std::array<uint32_t, 2> { 1, 2 });

	// Another seed plays other games.
	utils::random::seed(8);
	CHECK(TwoGames(streams)[0] != first[0]);
	utils::random::seed(std::mt19937::default_seed);
}

namespace {
	// What a game script's math.random(1, 1000000) rolls.
	std::array<lua_Number, 10> ScriptRolls() {
		lua_State* state = luaL_newstate();
		luaL_openlibs(state);
		std::array<lua_Number, 10> rolls {};
		for (auto& roll : rolls) {
			REQUIRE(luaL_dostring(state, "return math.random(1, 1000000)") == 0);
			roll = lua_tonumber(state, -1);
			lua_pop(state, 1);
		}
		lua_close(state);
		return rolls;
	}
}

TEST_CASE("a session seed replays the game scripts' math.random") {
	utils::random::seed_session(7);
	const auto first = ScriptRolls();
	CHECK(utils::random::current_seed() == 7);

	utils::random::seed_session(7);
	CHECK(ScriptRolls() == first);

	utils::random::seed_session(8);
	CHECK(ScriptRolls() != first);

	// seed() alone, as the checks call it, leaves math.random where it is.
	utils::random::seed_session(7);
	(void)ScriptRolls();
	utils::random::seed(7);
	CHECK(ScriptRolls() != first);

	utils::random::seed(std::mt19937::default_seed);
	std::srand(1);
}

TEST_CASE("the default seed rolls as the unseeded generator did") {
	// --check-scripts seeds with it, so its verdicts stay where they were before seeding.
	utils::random::seed(std::mt19937::default_seed);
	std::mt19937 unseeded;
	std::uniform_int_distribution<uint32_t> distribution(0, 1000000);
	for (int i = 0; i < 10; ++i) {
		CHECK(utils::random::get<uint32_t>(0, 1000000) == distribution(unseeded));
	}
	utils::random::seed(std::mt19937::default_seed);
}
