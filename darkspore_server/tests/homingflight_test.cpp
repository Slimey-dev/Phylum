
#include <doctest/doctest.h>

#include "game/homingflight.h"

using Game::HomingState;
using Game::SteerHoming;

namespace {
	constexpr float tick = 0.05f;
	const glm::vec3 east(1, 0, 0);
	const glm::vec3 north(0, 1, 0);
}

TEST_CASE("a homing shot with a delay flies, hangs, then aims again") {
	HomingState state;
	state.direction = east;
	glm::vec3 velocity = east * 6.f;

	// First period: along the kept direction at full speed, whatever the target does.
	for (int step = 0; step < 19; ++step) {
		velocity = SteerHoming(state, velocity, north, 6.f, 1.f, 0.f, tick);
	}
	CHECK(glm::length(velocity) == doctest::Approx(6.f));
	CHECK(velocity.x == doctest::Approx(6.f));
	CHECK_FALSE(state.paused);

	// Second period: it hangs.
	for (int step = 0; step < 10; ++step) {
		velocity = SteerHoming(state, velocity, north, 6.f, 1.f, 0.f, tick);
	}
	CHECK(state.paused);
	CHECK(glm::length(velocity) < 0.001f);

	// Third period: at the target as it is now, at once.
	for (int step = 0; step < 15; ++step) {
		velocity = SteerHoming(state, velocity, north, 6.f, 1.f, 0.f, tick);
	}
	CHECK_FALSE(state.paused);
	CHECK(velocity.y == doctest::Approx(6.f));
	CHECK(velocity.x == doctest::Approx(0.f).epsilon(0.001));
}

TEST_CASE("a homing shot without a delay turns at its turn rate") {
	HomingState state;
	glm::vec3 velocity = east * 10.f;

	// Half a second at the default pi per second: a quarter turn.
	for (int step = 0; step < 5; ++step) {
		velocity = SteerHoming(state, velocity, north, 10.f, 0.f, 0.f, 0.05f);
	}
	CHECK(glm::length(velocity) == doctest::Approx(10.f));
	CHECK(velocity.y > 6.9f);
	CHECK(velocity.y < 7.2f);

	for (int step = 0; step < 6; ++step) {
		velocity = SteerHoming(state, velocity, north, 10.f, 0.f, 0.f, 0.05f);
	}
	CHECK(velocity.y == doctest::Approx(10.f));
	CHECK_FALSE(state.paused);
}

TEST_CASE("a homing shot facing straight away from its target still turns") {
	HomingState state;
	const glm::vec3 velocity = SteerHoming(state, east * 5.f, -east, 5.f, 0.f, 1.f, 0.5f);

	CHECK(glm::length(velocity) == doctest::Approx(5.f));
	CHECK(velocity.x < 4.9f);
}
