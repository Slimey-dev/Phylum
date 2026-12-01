#include <doctest/doctest.h>

#include "game/pathcut.h"

#include <cmath>
#include <numbers>
#include <vector>

using Game::GroundBox;

TEST_CASE("a path through a box is cut at the box's edge less the walker's footprint") {
	// A door 12 wide (x) and 2 thick (y) at the origin.
	const std::vector<GroundBox> doors { { { 0, 0, 0 }, { 6, 1 }, 0.f } };
	std::vector<glm::vec3> path { { 0, -10, 0 }, { 0, 10, 0 } };
	CHECK(Game::CutPathAtBoxes(path, doors, 1.f));
	REQUIRE(path.size() == 2);
	CHECK(path.back().y == doctest::Approx(-2.f));
	CHECK(path.back().x == doctest::Approx(0.f));

	// Around a corner first: the cut is on the leg that meets it.
	std::vector<glm::vec3> corners { { 20, -10, 0 }, { 0, -10, 0 }, { 0, 10, 0 } };
	CHECK(Game::CutPathAtBoxes(corners, doors, 1.f));
	REQUIRE(corners.size() == 3);
	CHECK(corners.back().y == doctest::Approx(-2.f));
}

TEST_CASE("a path that misses every box is kept whole") {
	const std::vector<GroundBox> doors { { { 0, 0, 0 }, { 6, 1 }, 0.f } };
	std::vector<glm::vec3> path { { 10, -10, 0 }, { 10, 10, 0 } };
	const auto before = path;
	CHECK_FALSE(Game::CutPathAtBoxes(path, doors, 1.f));
	CHECK(path == before);
	std::vector<glm::vec3> none { { 0, -10, 0 }, { 0, 10, 0 } };
	CHECK_FALSE(Game::CutPathAtBoxes(none, {}, 1.f));
	CHECK(none.size() == 2);
}

TEST_CASE("a turned box is cut along its own axes") {
	// The same door turned 90 degrees: now 2 wide along x and 12 along y.
	const std::vector<GroundBox> doors { { { 0, 0, 0 }, { 6, 1 }, std::numbers::pi_v<float> / 2 } };
	std::vector<glm::vec3> along { { 0, -10, 0 }, { 0, 10, 0 } };
	CHECK(Game::CutPathAtBoxes(along, doors, 1.f));
	CHECK(along.back().y == doctest::Approx(-7.f));
	std::vector<glm::vec3> across { { -10, 0, 0 }, { 10, 0, 0 } };
	CHECK(Game::CutPathAtBoxes(across, doors, 1.f));
	CHECK(across.back().x == doctest::Approx(-2.f));
	// Beside it now: missed.
	std::vector<glm::vec3> beside { { 4, -10, 0 }, { 4, 10, 0 } };
	CHECK_FALSE(Game::CutPathAtBoxes(beside, doors, 1.f));
}

TEST_CASE("a path that starts against a box goes nowhere into it, but may lead away") {
	const std::vector<GroundBox> doors { { { 0, 0, 0 }, { 6, 1 }, 0.f } };
	std::vector<glm::vec3> into { { 0, -1.5f, 0 }, { 0, 10, 0 } };
	CHECK(Game::CutPathAtBoxes(into, doors, 1.f));
	REQUIRE(into.size() == 1);
	CHECK(into[0] == glm::vec3(0, -1.5f, 0));
	std::vector<glm::vec3> away { { 0, -1.5f, 0 }, { 0, -10, 0 } };
	CHECK_FALSE(Game::CutPathAtBoxes(away, doors, 1.f));
	CHECK(away.size() == 2);
	// Along the face it touches: no deeper, so not held on that first leg.
	std::vector<glm::vec3> along { { 0, -1.5f, 0 }, { 4, -1.5f, 0 } };
	CHECK_FALSE(Game::CutPathAtBoxes(along, doors, 1.f));
	CHECK(along.size() == 2);
	// Slanting in, however little: held.
	std::vector<glm::vec3> slant { { 0, -1.5f, 0 }, { 4, -1.4f, 0 } };
	CHECK(Game::CutPathAtBoxes(slant, doors, 1.f));
	CHECK(slant.size() == 1);
	CHECK(Game::IsNearBox(doors[0], { 6.5f, 1.5f, 0 }, 1.f));
	CHECK_FALSE(Game::IsNearBox(doors[0], { 7.5f, 0, 0 }, 1.f));
}

TEST_CASE("an NPC well inside a closed door's box walks out by its path; one against it is still held") {
	const std::vector<GroundBox> doors { { { 0, 0, 0 }, { 6, 1 }, 0.f } };
	// Half a metre inside the grown box (its face is at y = -2): in the doorway, released.
	std::vector<glm::vec3> inside { { 0, -1.5f, 0 }, { 0, 10, 0 } };
	CHECK_FALSE(Game::CutPathAtBoxes(inside, doors, 1.f, Game::npcDoorReleaseDepth));
	CHECK(inside.size() == 2);
	// A tenth of a metre in, as a walker the cut stopped on the face: held, as without a release depth.
	std::vector<glm::vec3> against { { 0, -1.9f, 0 }, { 0, 10, 0 } };
	CHECK(Game::CutPathAtBoxes(against, doors, 1.f, Game::npcDoorReleaseDepth));
	CHECK(against.size() == 1);
	// Released only on its first leg: a later leg back into the box is cut at its entry.
	std::vector<glm::vec3> back { { 0, -1.5f, 0 }, { 0, -5, 0 }, { 0, 10, 0 } };
	CHECK(Game::CutPathAtBoxes(back, doors, 1.f, Game::npcDoorReleaseDepth));
	REQUIRE(back.size() == 3);
	CHECK(back[2].y == doctest::Approx(-2.f));
	// Without a release depth (hero walks) the doorway holds it, as before.
	std::vector<glm::vec3> hero { { 0, -1.5f, 0 }, { 0, 10, 0 } };
	CHECK(Game::CutPathAtBoxes(hero, doors, 1.f));
	CHECK(hero.size() == 1);
}
