#include <doctest/doctest.h>

#include "game/walktimer.h"

using Game::WalkTimer;

TEST_CASE("a walk counts down at the move speed") {
	WalkTimer walk;
	walk.Start({ 0, 0, 0 }, { 10, 0, 0 }, 5.f);
	CHECK(walk.GetDistanceLeft() == doctest::Approx(10.f));
	walk.Advance(1.f, 5.f);
	CHECK(walk.GetDistanceLeft() == doctest::Approx(5.f));
	CHECK(walk.IsWalking());
	walk.Advance(2.f, 5.f);
	CHECK(walk.GetDistanceLeft() == doctest::Approx(0.f));
	CHECK_FALSE(walk.IsWalking());
}

TEST_CASE("mid-walk the object is part way along the line") {
	WalkTimer walk;
	walk.Start({ 2, 4, 1 }, { 2, 14, 3 }, 2.f);
	walk.Advance(1.f, 2.f);
	const auto position = walk.GetPosition();
	CHECK(position.x == doctest::Approx(2.f));
	CHECK(position.y == doctest::Approx(6.f));
	CHECK(position.z == doctest::Approx(1.4f));
}

TEST_CASE("a finished, cleared or untimed walk is at its goal") {
	WalkTimer walk;
	walk.Start({ 0, 0, 0 }, { 0, 8, 0 }, 4.f);
	walk.Advance(5.f, 4.f);
	CHECK(walk.GetPosition().y == doctest::Approx(8.f));

	walk.Start({ 0, 0, 0 }, { 0, 8, 0 }, 4.f);
	walk.Clear();
	CHECK_FALSE(walk.IsWalking());
	CHECK(walk.GetPosition().y == doctest::Approx(8.f));

	walk.Start({ 0, 0, 0 }, { 0, 8, 0 }, 0.f);
	CHECK_FALSE(walk.IsWalking());
	CHECK(walk.GetPosition().y == doctest::Approx(8.f));
}

TEST_CASE("a new walk during one starts where the walker is on it") {
	WalkTimer walk;
	walk.Start({ 0, 0, 0 }, { 10, 0, 0 }, 5.f);
	walk.Advance(1.f, 5.f);
	// An untracked walk: the server stands on the old goal (10, 0); the walker is at 5, 0.
	walk.Start({ 10, 0, 0 }, { 5, 6, 0 }, 3.f);
	CHECK(walk.GetDistanceLeft() == doctest::Approx(6.f));
	walk.Advance(1.f, 3.f);
	CHECK(walk.GetPosition().x == doctest::Approx(5.f));
	CHECK(walk.GetPosition().y == doctest::Approx(3.f));
}

TEST_CASE("height does not lengthen a walk") {
	WalkTimer walk;
	walk.Start({ 0, 0, 0 }, { 3, 4, 50 }, 5.f);
	CHECK(walk.GetDistanceLeft() == doctest::Approx(5.f));
}

TEST_CASE("a walk that stops short ends its stop distance before the goal") {
	using Game::StopShort;
	const auto end = StopShort({ 0, 0, 0 }, { 10, 0, 0 }, 3.f);
	CHECK(end.x == doctest::Approx(7.f));
	CHECK(end.y == doctest::Approx(0.f));

	// Already within the distance it stays put; no distance walks all the way.
	CHECK(StopShort({ 1, 1, 0 }, { 2, 1, 0 }, 3.f) == glm::vec3(1, 1, 0));
	CHECK(StopShort({ 0, 0, 0 }, { 4, 3, 0 }, 0.f) == glm::vec3(4, 3, 0));
}

TEST_CASE("a negative speed is an untimed walk, not one that runs backwards") {
	Game::WalkTimer walk;
	walk.Start({ 0, 0, 0 }, { 10, 0, 0 }, -2.f);
	walk.Advance(1.f, -2.f);
	CHECK_FALSE(walk.IsWalking());
	CHECK(walk.GetPosition() == glm::vec3(10, 0, 0));

	// Slowed below -100% mid-walk, it stands still rather than walking back.
	walk.Start({ 0, 0, 0 }, { 10, 0, 0 }, 2.f);
	walk.Advance(1.f, -3.f);
	CHECK(walk.GetDistanceLeft() == doctest::Approx(10.f));
}

TEST_CASE("the speed is read at each step, as the client reads it every frame") {
	WalkTimer walk;
	walk.Start({ 0, 0, 0 }, { 20, 0, 0 }, 3.f);
	// Out of combat at 3, then in combat at 5.
	walk.Advance(1.f, 3.f);
	walk.Advance(1.f, 5.f);
	CHECK(walk.GetPosition().x == doctest::Approx(8.f));
	// Rooted: speed 0 holds it where it is, still walking.
	walk.Advance(1.f, 0.f);
	CHECK(walk.GetPosition().x == doctest::Approx(8.f));
	CHECK(walk.IsWalking());
}

TEST_CASE("the point ahead lies on the walk, at most at its end") {
	WalkTimer walk;
	walk.Start({ 0, 0, 0 }, { 10, 0, 0 }, 4.f);
	walk.Advance(1.f, 4.f);
	// 0.75 s at 4 units a second ahead of 4, 0.
	const auto ahead = walk.GetPointAhead(Game::LookaheadDistance(4.f));
	CHECK(ahead.x == doctest::Approx(7.f));
	CHECK(ahead.y == doctest::Approx(0.f));

	// Near the end it is the end, and so once the walk is over.
	walk.Advance(1.f, 4.f);
	CHECK(walk.GetPointAhead(3.f) == glm::vec3(10, 0, 0));
	walk.Advance(1.f, 4.f);
	CHECK(walk.GetPointAhead(3.f) == glm::vec3(10, 0, 0));
	CHECK(walk.GetEnd() == glm::vec3(10, 0, 0));
}

TEST_CASE("the lookahead is three quarters of a second at the speed") {
	CHECK(Game::LookaheadDistance(4.f) == doctest::Approx(3.f));
	CHECK(Game::LookaheadDistance(-1.f) == doctest::Approx(0.f));
}
