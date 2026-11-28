// Include
#include "sporenet/accountid.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdlib>

namespace {
	std::array<int, 5> RandRolls() {
		std::array<int, 5> rolls {};
		for (auto& roll : rolls) {
			roll = std::rand();
		}
		return rolls;
	}
}

TEST_CASE("a sign-up leaves the scripts' math.random alone") {
	// math.random is rand(). A sign-up during a session must not reseed it or take a roll from it.
	std::srand(7);
	const auto before = RandRolls();
	std::srand(7);
	const auto id = SporeNet::NewAccountId();
	CHECK(RandRolls() == before);
	CHECK(id >= 0);
	CHECK(id <= RAND_MAX);
	std::srand(1);
}
