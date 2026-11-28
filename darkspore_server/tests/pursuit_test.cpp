#include <doctest/doctest.h>

#include "game/pursuit.h"

#include <cmath>

using Game::Pursuit;

namespace {
	float Ground(const glm::vec3& a, const glm::vec3& b) {
		return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
	}
}

TEST_CASE("a mob walks straight at its target and stops just inside the distance") {
	Pursuit pursuit;
	const auto goal = pursuit.Next(3, { 20, 0, 0 }, { 0, 0, 0 }, 5.f, 0.f, false, 1000);
	REQUIRE(goal);
	// The range unchanged (the shipped GetAdjustedRange is the identity), a hair inside so rounding
	// never leaves it out of reach.
	CHECK(goal->x == doctest::Approx(5.f - Pursuit::insideReach));
	CHECK(goal->x < 5.f);
	CHECK(goal->y == doctest::Approx(0.f));
}

TEST_CASE("the goal is within the distance in 3D when the agent stands higher than its target") {
	// A mob on the mesh stands about 0.4 above a hero's reported ground; across the ground alone it
	// would stop out of reach of a melee swing.
	Pursuit pursuit;
	const glm::vec3 target(0, 0, 0);
	const auto goal = pursuit.Next(3, { 10, 0, 0.4f }, target, 2.5f, 0.f, false, 1000);
	REQUIRE(goal);
	const glm::vec3 end(goal->x, goal->y, 0.4f);
	CHECK(glm::distance(end, target) < 2.5f);
	CHECK(glm::distance(end, target) == doctest::Approx(2.5f - Pursuit::insideReach));

	// Higher than the reach itself: it walks under the target, which is the closest it gets.
	Pursuit above;
	const auto under = above.Next(3, { 10, 0, 0 }, { 0, 0, 9 }, 2.5f, 0.f, false, 1000);
	REQUIRE(under);
	CHECK(Ground(*under, { 0, 0, 0 }) == doctest::Approx(0.f));
}

TEST_CASE("a pursuit is not sent again until the target moved three quarters of a unit") {
	Pursuit pursuit;
	REQUIRE(pursuit.Next(3, { 20, 0, 0 }, { 0, 0, 0 }, 5.f, 0.f, false, 1000));
	CHECK_FALSE(pursuit.Next(3, { 19, 0, 0 }, { 0, 0.5f, 0 }, 5.f, 0.f, true, 1500));
	CHECK(pursuit.Next(3, { 18, 0, 0 }, { 0, 0.8f, 0 }, 5.f, 0.f, true, 1750));
}

TEST_CASE("a pursuit is sent at most every 250 ms") {
	Pursuit pursuit;
	REQUIRE(pursuit.Next(3, { 20, 0, 0 }, { 0, 0, 0 }, 5.f, 0.f, false, 1000));
	CHECK_FALSE(pursuit.Next(3, { 20, 0, 0 }, { 0, 3, 0 }, 5.f, 0.f, true, 1200));
	CHECK(pursuit.Next(3, { 20, 0, 0 }, { 0, 3, 0 }, 5.f, 0.f, true, 1250));
}

TEST_CASE("an agent that arrived while its target moved a little goes after it again") {
	Pursuit pursuit;
	REQUIRE(pursuit.Next(3, { 20, 0, 0 }, { 0, 0, 0 }, 5.f, 0.f, false, 1000));
	// Still walking: half a unit is not worth a resend.
	CHECK_FALSE(pursuit.Next(3, { 5, 0, 0 }, { 0.5f, 0, 0 }, 5.f, 0.f, true, 3000));
	// Arrived and out of reach by that half unit: it goes again.
	CHECK(pursuit.Next(3, { 5, 0, 0 }, { 0.5f, 0, 0 }, 5.f, 0.f, false, 3250));
	// Arrived, and the target stood still: nothing new to send.
	CHECK_FALSE(pursuit.Next(3, { 5.5f, 0, 0 }, { 0.5f, 0, 0 }, 5.f, 0.f, false, 3500));
}

TEST_CASE("a walk that ended short of its goal is sent again while the target stands still") {
	// A knockback, a slide, a push, a stop or a teleport ends the walk away from the goal; the target
	// did not move, and the mob stood there until it did.
	Pursuit pursuit;
	const glm::vec3 target(0, 0, 0);
	const auto first = pursuit.Next(3, { 20, 0, 0 }, target, 2.f, 0.f, false, 1000);
	REQUIRE(first);
	// Still walking: nothing new.
	CHECK_FALSE(pursuit.Next(3, { 12, 0, 0 }, target, 2.f, 0.f, true, 2000));
	// Knocked back to 15 and standing there: the same goal again, from there.
	const auto again = pursuit.Next(3, { 15, 0, 0 }, target, 2.f, 0.f, false, 2250);
	REQUIRE(again);
	CHECK(Ground(*again, *first) < 0.01f);
	// Not sooner than 250 ms after that one, though.
	CHECK_FALSE(pursuit.Next(3, { 14, 0, 0 }, target, 2.f, 0.f, false, 2400));
	// Arrived after all: nothing.
	CHECK_FALSE(pursuit.Next(3, *again, target, 2.f, 0.f, false, 4000));
}

TEST_CASE("another distance to the same target is sent again") {
	// A gambit with a shorter range takes over the pursuit of the same target.
	Pursuit pursuit;
	const glm::vec3 target(0, 0, 0);
	const auto far = pursuit.Next(3, { 30, 0, 0 }, target, 15.f, 0.f, false, 1000);
	REQUIRE(far);
	const auto near = pursuit.Next(3, *far, target, 2.f, 0.f, false, 2000);
	REQUIRE(near);
	CHECK(Ground(*near, target) == doctest::Approx(2.f - Pursuit::insideReach));
	// Also while the walk to the far one is still under way.
	Pursuit walking;
	REQUIRE(walking.Next(3, { 30, 0, 0 }, target, 15.f, 0.f, false, 1000));
	CHECK(walking.Next(3, { 25, 0, 0 }, target, 2.f, 0.f, true, 1250));
}

TEST_CASE("a goal the last walk got nowhere toward is asked once more, then held") {
	// The mesh cannot take the agent closer (its goal is over a chasm): each resend planned a walk of
	// no length, and every 250 ms went out as a new walk command.
	Pursuit pursuit;
	const glm::vec3 target(0, 0, 0);
	REQUIRE(pursuit.Next(3, { 30, 0, 0 }, target, 2.f, 0.f, false, 1000));
	// It walked to the edge of its island at 20 and stopped there.
	const glm::vec3 edge(20, 0, 0);
	REQUIRE(pursuit.Next(3, edge, target, 2.f, 0.f, false, 2000));
	// Planned from the edge, it got nowhere: once more...
	REQUIRE(pursuit.Next(3, edge, target, 2.f, 0.f, false, 2250));
	// ... and then not again, however long it stands.
	for (uint64_t now = 2500; now < 6000; now += 250) {
		CHECK_FALSE(pursuit.Next(3, edge, target, 2.f, 0.f, false, now));
	}
	// Once the target moved on far enough to give another goal, it tries again.
	CHECK(pursuit.Next(3, edge, { 0, 1, 0 }, 2.f, 0.f, false, 6000));
}

TEST_CASE("a pet's slot keeps its bearing while the target walks, so the goal does not spin") {
	// The old pursuit turned its side by (id % 4 - 1.5) rad on every resend: 86 degrees each time.
	Pursuit pursuit;
	const float spread = 1.5f;
	glm::vec3 target { 0, 0, 0 };
	auto goal = pursuit.Next(7, { 10, 0, 0 }, target, 3.f, spread, false, 0);
	REQUIRE(goal);
	const auto bearing = pursuit.GetBearing();
	CHECK(Ground(*goal, target) == doctest::Approx(3.f - Pursuit::insideReach));
	CHECK(bearing.x == doctest::Approx(std::cos(spread)));
	CHECK(bearing.y == doctest::Approx(std::sin(spread)));

	// The target walks along +Y at 4 units a second; every resend is the same slot moved with it.
	glm::vec3 last = *goal;
	for (int step = 1; step <= 8; ++step) {
		target.y += 1.f;
		// The agent is somewhere on its way; where does not turn the slot.
		goal = pursuit.Next(7, { 10.f - step, static_cast<float>(step), 0 }, target, 3.f, spread, true, step * 250);
		REQUIRE(goal);
		CHECK(pursuit.GetBearing().x == doctest::Approx(bearing.x));
		CHECK(pursuit.GetBearing().y == doctest::Approx(bearing.y));
		// The goal moves as far as the target did, never around it.
		CHECK(Ground(*goal, last) == doctest::Approx(1.f));
		last = *goal;
	}
}

TEST_CASE("a mob keeps to the line from where it walked, not from its last goal") {
	Pursuit pursuit;
	REQUIRE(pursuit.Next(3, { 20, 0, 0 }, { 0, 0, 0 }, 5.f, 0.f, false, 0));
	// It walked to 15, 0 and the target stepped to 0, 1: the goal is 5 short of the target on the
	// line from 15, 0, not turned around it.
	const auto goal = pursuit.Next(3, { 15, 0, 0 }, { 0, 1, 0 }, 5.f, 0.f, true, 250);
	REQUIRE(goal);
	CHECK(Ground(*goal, { 0, 1, 0 }) == doctest::Approx(5.f - Pursuit::insideReach));
	CHECK(goal->x > 4.9f);
	CHECK(Ground(*goal, { 5, 0, 0 }) < 1.2f);
}

TEST_CASE("another target starts a new pursuit with a new bearing") {
	Pursuit pursuit;
	REQUIRE(pursuit.Next(3, { 10, 0, 0 }, { 0, 0, 0 }, 3.f, 1.f, false, 0));
	const auto goal = pursuit.Next(4, { 10, 0, 0 }, { 10, 10, 0 }, 3.f, 0.f, true, 100);
	REQUIRE(goal);
	CHECK(goal->x == doctest::Approx(10.f));
	CHECK(goal->y == doctest::Approx(7.f + Pursuit::insideReach));
	CHECK(pursuit.GetTargetId() == 4);

	pursuit.Reset();
	CHECK(pursuit.GetTargetId() == 0);
	CHECK(pursuit.Next(4, { 10, 0, 0 }, { 10, 10, 0 }, 3.f, 0.f, true, 150));
}

TEST_CASE("the goal stays at the target's height") {
	Pursuit pursuit;
	const auto goal = pursuit.Next(3, { 20, 0, 5 }, { 0, 0, 1 }, 5.f, 0.f, false, 0);
	REQUIRE(goal);
	CHECK(goal->z == doctest::Approx(1.f));
	// 4 higher than the target: 3 across the ground for 5 in 3D.
	CHECK(goal->x == doctest::Approx(std::sqrt(std::pow(5.f - Pursuit::insideReach, 2.f) - 16.f)));
}
