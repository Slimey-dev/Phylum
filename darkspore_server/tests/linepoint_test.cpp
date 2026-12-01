
// Include
#include <doctest/doctest.h>

#include "game/linepoint.h"

using Game::LinePoint::Closest;
using Game::LinePoint::Distance;

TEST_CASE("LinePoint: a point beside the middle of a segment drops straight onto it") {
	const glm::vec3 closest = Closest({ 5.f, 3.f, 0.f }, { 0.f, 0.f, 0.f }, { 10.f, 0.f, 0.f });
	CHECK(closest.x == doctest::Approx(5.f));
	CHECK(closest.y == doctest::Approx(0.f));
	CHECK(closest.z == doctest::Approx(0.f));
	CHECK(Distance({ 5.f, 3.f, 0.f }, { 0.f, 0.f, 0.f }, { 10.f, 0.f, 0.f }) == doctest::Approx(3.f));
}

TEST_CASE("LinePoint: the line is a segment, so a point past either end gets that end") {
	const glm::vec3 start{ 0.f, 0.f, 0.f };
	const glm::vec3 end{ 10.f, 0.f, 0.f };
	CHECK(Closest({ -4.f, 3.f, 0.f }, start, end) == start);
	CHECK(Distance({ -4.f, 3.f, 0.f }, start, end) == doctest::Approx(5.f));
	CHECK(Closest({ 13.f, 4.f, 0.f }, start, end) == end);
	CHECK(Distance({ 13.f, 4.f, 0.f }, start, end) == doctest::Approx(5.f));
	// Exactly level with an end: that end (d <= 0 and d >= length squared both count).
	CHECK(Closest({ 0.f, 2.f, 0.f }, start, end) == start);
	CHECK(Closest({ 10.f, 2.f, 0.f }, start, end) == end);
}

TEST_CASE("LinePoint: height counts") {
	CHECK(Distance({ 5.f, 0.f, 4.f }, { 0.f, 0.f, 0.f }, { 10.f, 0.f, 0.f }) == doctest::Approx(4.f));
	const glm::vec3 closest = Closest({ 1.f, 1.f, 5.f }, { 0.f, 0.f, 0.f }, { 0.f, 0.f, 10.f });
	CHECK(closest.z == doctest::Approx(5.f));
	CHECK(closest.x == doctest::Approx(0.f));
}

TEST_CASE("LinePoint: a segment of no length is its start") {
	const glm::vec3 spot{ 2.f, 2.f, 2.f };
	CHECK(Closest({ 5.f, 6.f, 2.f }, spot, spot) == spot);
	CHECK(Distance({ 5.f, 6.f, 2.f }, spot, spot) == doctest::Approx(5.f));
}
