// Include
#include "game/level.h"

#include <doctest/doctest.h>

#include <type_traits>

using namespace Game;

TEST_CASE("A markerset whose file is missing is not loaded") {
	Markerset markerset;
	CHECK_FALSE(markerset.IsLoaded());
	CHECK_FALSE(markerset.Load("", "no_such_markerset_for_the_test.Markerset"));
	CHECK_FALSE(markerset.IsLoaded());
	CHECK(markerset.GetMarkers().empty());
}

TEST_CASE("Level moves without a copy") {
	CHECK(std::is_nothrow_move_constructible_v<Level>);
	CHECK(std::is_nothrow_move_assignable_v<Level>);
	CHECK(std::is_copy_constructible_v<Level>);
}
