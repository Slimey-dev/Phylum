
#include <doctest/doctest.h>

#include "game/projectilerange.h"

#include <cmath>

using Game::ProjectileRangeLeft;
using Game::ProjectileStep;

namespace {
	// Flies a straight shot the way Locomotion::Projectile and WaitForProjectile's resume test do,
	// in fixed 50 ms ticks, and returns the tick on which the wait ends on its range (0: never).
	int TicksToRangeEnd(glm::vec3 position, const glm::vec3& direction, float speed, float range, int maxTicks) {
		const glm::vec3 start = position;
		const glm::vec3 velocity = glm::normalize(direction) * speed;
		for (int tick = 1; tick <= maxTicks; ++tick) {
			position += ProjectileStep(range, start, position, velocity * 0.05f).movement;
			if (!(ProjectileRangeLeft(range, start, position) > 0)) {
				return tick;
			}
		}
		return 0;
	}
}

TEST_CASE("a missed shot whose last step rounds short of its range still ends there") {
	// The case from the evening play test of 2026-11-28: without the tolerance this leaves
	// 3.8e-6 m of range for ever and the wait never ends.
	const int expected = static_cast<int>(std::ceil(50.f / 4.f / 0.05f)) + 1;
	const int ticks = TicksToRangeEnd({ 366.64f, 658.17f, 0 }, { 0.154f, -0.207f, 0 }, 4, 50, 10 * expected);

	CHECK(ticks > 0);
	CHECK(ticks <= expected);
}

TEST_CASE("every straight miss ends at its range, wherever it is fired from") {
	int stuck = 0;
	for (int i = 0; i < 400; ++i) {
		const float x = 200.f + std::fmod(i * 17.31f, 700.f);
		const float y = 200.f + std::fmod(i * 29.77f, 700.f);
		const float angle = i * 0.731f;
		const float range = (i % 2) ? 50.f : 30.f;
		const float speed = (i % 3) ? 4.f : 8.f;
		const int maxTicks = static_cast<int>(range / speed / 0.05f) + 5;
		if (TicksToRangeEnd({ x, y, 5 }, { std::cos(angle), std::sin(angle), 0 }, speed, range, maxTicks) == 0) {
			++stuck;
		}
	}

	CHECK(stuck == 0);
}

TEST_CASE("a shot with range left reports it, and a spent one reports none") {
	const glm::vec3 start(0, 0, 0);

	CHECK(ProjectileRangeLeft(10, start, { 4, 0, 0 }) == doctest::Approx(6));
	CHECK(ProjectileRangeLeft(10, start, { 9.9999f, 0, 0 }) == 0);
	CHECK(ProjectileRangeLeft(10, start, { 12, 0, 0 }) == 0);
}

TEST_CASE("the step that reaches the range is cut to it, and a spent shot does not move") {
	const glm::vec3 start(0, 0, 0);

	const auto last = ProjectileStep(10, start, { 9, 0, 0 }, { 2, 0, 0 });
	CHECK(last.reachesRange);
	CHECK(last.movement.x == doctest::Approx(1));

	const auto spent = ProjectileStep(10, start, { 10, 0, 0 }, { 2, 0, 0 });
	CHECK(spent.reachesRange);
	CHECK(spent.movement.x == 0);

	const auto free = ProjectileStep(0, start, { 100, 0, 0 }, { 2, 0, 0 });
	CHECK_FALSE(free.reachesRange);
	CHECK(free.movement.x == 2);
}
