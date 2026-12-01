#include <doctest/doctest.h>

#include "game/navigation.h"
#include "game/walktimer.h"
#include "navmesh_builder.h"

#include <cmath>
#include <set>
#include <utility>
#include <vector>

using Game::NavMesh;
using Game::WalkPlan;
using Game::WalkRoute;
using Game::WalkTimer;
using namespace NavMeshBuilder;

namespace {
	// 7 x 7 cells of 2 m with a 3 x 3 block missing from the middle: x and y from 4 to 10 are a wall.
	const std::set<std::pair<int, int>> wall = {
		{ 2, 2 }, { 3, 2 }, { 4, 2 }, { 2, 3 }, { 3, 3 }, { 4, 3 }, { 2, 4 }, { 3, 4 }, { 4, 4 } };

	// Layer 0 (radius 1): the field around the wall. Layer 1 (radius 2): two islands 100 m apart.
	NavMesh WallMesh() {
		TestLayer islands = Grid(2, 2, {}, 2.f, { 0, 0 }, 0.f, 2.f);
		const TestLayer far = Grid(2, 2, {}, 2.f, { 100, 0 }, 0.f, 2.f);
		const int shift = static_cast<int>(islands.polygons.size());
		for (TestPolygon polygon : far.polygons) {
			for (int& neighbour : polygon.neighbours) {
				neighbour = neighbour < 0 ? -1 : neighbour + shift;
			}
			islands.polygons.push_back(polygon);
		}
		const auto bytes = BuildMesh({ Grid(7, 7, wall), islands });
		NavMesh mesh;
		REQUIRE(mesh.Parse(bytes.data(), bytes.size()));
		return mesh;
	}

	bool OnMesh(const NavMesh& mesh, const glm::vec3& point, uint32_t layer = 0) {
		return mesh.Locate(point, layer, 0.02f).has_value();
	}

	bool InWall(const glm::vec3& point) {
		return point.x > 4.01f && point.x < 9.99f && point.y > 4.01f && point.y < 9.99f;
	}

	float Sideways(const glm::vec3& a, const glm::vec3& b) {
		return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
	}

	// Distance from a point to the segment a-b, sideways.
	float ToSegment(const glm::vec3& point, const glm::vec3& a, const glm::vec3& b) {
		const glm::vec2 p(point), s(a), e(b);
		const glm::vec2 leg = e - s;
		const float length = glm::dot(leg, leg);
		const float t = length > 0 ? std::clamp(glm::dot(p - s, leg) / length, 0.f, 1.f) : 0.f;
		return glm::length(p - (s + leg * t));
	}
}

TEST_CASE("a walk around a wall follows the mesh's corners, and the walker never enters the wall") {
	const auto mesh = WallMesh();
	const glm::vec3 from(1, 7, 0), goal(13, 7, 0);

	const WalkPlan plan = Game::PlanWalk(&mesh, 0.9f, from, goal, 0.f);
	CHECK(plan.route == WalkRoute::Mesh);
	CHECK(plan.layer == 0);
	REQUIRE(plan.points.size() > 2);
	CHECK(plan.points.front() == from);
	CHECK(Sideways(plan.points.back(), goal) < 0.01f);
	// Around the wall: longer than the 12 m straight line. The test mesh gives every link the same
	// cost, so the search takes a corridor of fewest cells, not the shortest (16.3 m against 14.5).
	const float length = NavMesh::PathLength(plan.points);
	CHECK(length > 14.f);
	CHECK(length < 17.f);

	WalkTimer walk;
	walk.Start(plan.points);
	int steps = 0;
	while (walk.IsWalking() && steps < 200) {
		walk.Advance(0.05f, 4.f);
		const auto at = walk.GetPosition();
		REQUIRE_FALSE(InWall(at));
		REQUIRE(OnMesh(mesh, at));
		// The partial goal the clients walk to is on the mesh too, never across the wall.
		const auto ahead = walk.GetPointAhead(Game::LookaheadDistance(4.f));
		REQUIRE(OnMesh(mesh, ahead));
		REQUIRE_FALSE(InWall(ahead));
		++steps;
	}
	CHECK_FALSE(walk.IsWalking());
	CHECK(Sideways(walk.GetPosition(), goal) < 0.01f);
	// The path's length at 4 m a second, in 50 ms steps.
	CHECK(steps == static_cast<int>(std::ceil(length / 0.2f - 0.001f)));
}

TEST_CASE("the lookahead is measured along the next two corners, each leg from its own start") {
	// 0x9e9770: the first leg longer than the distance holds the point, that far from the leg's start.
	WalkTimer walk;
	walk.Start({ { 0, 0, 0 }, { 10, 0, 0 }, { 10, 10, 0 }, { 0, 10, 0 } });
	CHECK(walk.GetDistanceLeft() == doctest::Approx(30.f));

	walk.Advance(5.f, 1.f);
	CHECK(walk.GetPointAhead(3.f) == glm::vec3(8, 0, 0));

	// 2 m before the corner: past it, 3 m along the next leg, not across the corner.
	walk.Advance(3.f, 1.f);
	CHECK(walk.GetPosition() == glm::vec3(8, 0, 0));
	const auto pastCorner = walk.GetPointAhead(3.f);
	CHECK(pastCorner.x == doctest::Approx(10.f));
	CHECK(pastCorner.y == doctest::Approx(3.f));

	// On the corner it heads up the next leg.
	walk.Advance(2.f, 1.f);
	CHECK(walk.GetHeading().y > 0.99f);
	CHECK(walk.GetPointAhead(3.f).y == doctest::Approx(3.f));

	// Two short legs ahead: the second corner, never further.
	WalkTimer zigzag;
	zigzag.Start({ { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 5, 1, 0 } });
	CHECK(zigzag.GetPointAhead(3.f) == glm::vec3(1, 1, 0));

	// The last leg: the end.
	walk.Advance(18.f, 1.f);
	CHECK(walk.GetPointAhead(3.f) == glm::vec3(0, 10, 0));
}

TEST_CASE("a path walk is timed along its corners and faces its leg") {
	WalkTimer walk;
	walk.Start({ { 0, 0, 0 }, { 4, 0, 0 }, { 4, 3, 2 } });
	CHECK(walk.GetDistanceLeft() == doctest::Approx(7.f));
	CHECK(walk.GetHeading().x > 0.99f);

	walk.Advance(1.f, 5.f);
	const auto at = walk.GetPosition();
	CHECK(at.x == doctest::Approx(4.f));
	CHECK(at.y == doctest::Approx(1.f));
	CHECK(at.z == doctest::Approx(2.f / 3.f));
	CHECK(walk.GetHeading().y > 0.99f);

	walk.Advance(1.f, 5.f);
	CHECK_FALSE(walk.IsWalking());
	CHECK(walk.GetPosition() == glm::vec3(4, 3, 2));
	CHECK(walk.GetHeading() == glm::vec3(0.f));

	// A path of one point is no walk; an empty one is none either.
	walk.Start({ { 2, 2, 0 } });
	CHECK_FALSE(walk.IsWalking());
	CHECK(walk.GetEnd() == glm::vec3(2, 2, 0));
}

TEST_CASE("without a mesh, or with the walker off it, a walk is the straight line, never standing still") {
	const auto mesh = WallMesh();
	const glm::vec3 from(1, 7, 0), goal(13, 7, 0);

	SUBCASE("no mesh") {
		const auto plan = Game::PlanWalk(nullptr, 0.9f, from, goal, 3.f);
		CHECK(plan.route == WalkRoute::NoMesh);
		REQUIRE(plan.points.size() == 2);
		CHECK(plan.points[0] == from);
		CHECK(plan.points[1] == Game::StopShort(from, goal, 3.f));

		NavMesh empty;
		CHECK(Game::PlanWalk(&empty, 0.9f, from, goal, 0.f).route == WalkRoute::NoMesh);
	}
	SUBCASE("the walker is further than 10 m from the mesh") {
		const glm::vec3 away(-30, 7, 0);
		const auto plan = Game::PlanWalk(&mesh, 0.9f, away, goal, 0.f);
		CHECK(plan.route == WalkRoute::OffMesh);
		REQUIRE(plan.points.size() == 2);
		CHECK(plan.points[1] == goal);
	}
}

TEST_CASE("a goal further than 10 m from the walker's island ends at the island's closest spot") {
	// The straight line went over the void between the islands (or through a wall), where no client's
	// mover goes.
	const auto mesh = WallMesh();
	SUBCASE("on another island") {
		const auto plan = Game::PlanWalk(&mesh, 1.5f, { 1, 1, 0 }, { 101, 1, 0 }, 0.f);
		CHECK(plan.layer == 1);
		CHECK(plan.route == WalkRoute::Mesh);
		CHECK(plan.goalOffMesh > 90.f);
		REQUIRE(plan.points.size() >= 2);
		CHECK(plan.points.back().x == doctest::Approx(4.f));
		CHECK(plan.points.back().y == doctest::Approx(1.f));
		for (const auto& point : plan.points) {
			CHECK(OnMesh(mesh, point, 1));
		}
	}
	SUBCASE("far out in the void") {
		const auto plan = Game::PlanWalk(&mesh, 0.9f, { 1, 7, 0 }, { 1, 40, 0 }, 0.f);
		CHECK(plan.route == WalkRoute::Mesh);
		CHECK(plan.goalOffMesh == doctest::Approx(26.f));
		CHECK(plan.points.back().y == doctest::Approx(14.f));
		for (const auto& point : plan.points) {
			CHECK(OnMesh(mesh, point));
		}
	}
}

TEST_CASE("a goal off the mesh ends at the closest spot the walker can reach") {
	const auto mesh = WallMesh();
	// In the wall: the walk ends on its nearest edge, 2 m out.
	const auto plan = Game::PlanWalk(&mesh, 0.9f, { 1, 7, 0 }, { 6, 7, 0 }, 0.f);
	CHECK(plan.route == WalkRoute::Mesh);
	CHECK(plan.goalOffMesh == doctest::Approx(2.f));
	CHECK(plan.points.back().x == doctest::Approx(4.f));
	CHECK(plan.points.back().y == doctest::Approx(7.f));

	// A walker beside the mesh steps onto it first.
	const auto stepOn = Game::PlanWalk(&mesh, 0.9f, { -2, 1, 0 }, { 3, 1, 0 }, 0.f);
	CHECK(stepOn.route == WalkRoute::Mesh);
	REQUIRE(stepOn.points.size() >= 3);
	CHECK(stepOn.points[0] == glm::vec3(-2, 1, 0));
	CHECK(stepOn.points[1].x == doctest::Approx(0.f));
}

TEST_CASE("a path walk stops short where it first comes within the stop distance") {
	const auto mesh = WallMesh();
	const glm::vec3 goal(13, 7, 0);
	const auto plan = Game::PlanWalk(&mesh, 0.9f, { 1, 7, 0 }, goal, 5.f);
	CHECK(plan.route == WalkRoute::Mesh);
	CHECK(glm::distance(plan.points.back(), goal) == doctest::Approx(5.f).epsilon(0.001));
	for (const auto& point : plan.points) {
		CHECK(OnMesh(mesh, point));
	}

	// On a bend it stops on the first leg once the goal is in reach across the corner.
	std::vector<glm::vec3> path { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 10, 0 } };
	Game::StopShortOnPath(path, { 10, 10, 0 }, 10.5f);
	REQUIRE(path.size() == 2);
	CHECK(glm::distance(path[1], glm::vec3(10, 10, 0)) == doctest::Approx(10.5f));
	CHECK(path[1].y == doctest::Approx(0.f));

	// On two points it is StopShort, and within the distance already it stays put.
	std::vector<glm::vec3> line { { 0, 0, 0 }, { 10, 0, 0 } };
	Game::StopShortOnPath(line, { 10, 0, 0 }, 3.f);
	CHECK(line.back() == Game::StopShort({ 0, 0, 0 }, { 10, 0, 0 }, 3.f));
	std::vector<glm::vec3> near { { 1, 1, 0 }, { 2, 1, 0 } };
	Game::StopShortOnPath(near, { 2, 1, 0 }, 3.f);
	REQUIRE(near.size() == 1);
	CHECK(near[0] == glm::vec3(1, 1, 0));
}

TEST_CASE("a path walk keeps the walker's height above the mesh") {
	const auto mesh = WallMesh();
	// The mesh is at z 0; a creature standing 0.4 below it keeps that.
	const auto plan = Game::PlanWalk(&mesh, 0.9f, { 1, 7, -0.4f }, { 13, 7, -0.4f }, 0.f);
	for (const auto& point : plan.points) {
		CHECK(point.z == doctest::Approx(-0.4f));
	}
}

TEST_CASE("the nLocomotion queries answer on the mesh, and as before without one") {
	const auto mesh = WallMesh();
	const glm::vec3 agent(1, 7, 0);

	SUBCASE("closest position") {
		const auto inWall = Game::ClosestPosition(&mesh, 0, { 5, 6, 0 });
		REQUIRE(inWall);
		CHECK(inWall->x == doctest::Approx(4.f));
		CHECK(inWall->y == doctest::Approx(6.f));
		// Far off still finds the mesh, as the client looks at any distance.
		CHECK(Game::ClosestPosition(&mesh, 0, { 300, 7, 0 }).has_value());
		CHECK_FALSE(Game::ClosestPosition(nullptr, 0, { 7, 7, 0 }).has_value());
	}
	SUBCASE("reachable") {
		CHECK(Game::IsPositionReachable(&mesh, 0, agent, { 13, 13, 0 }));
		CHECK_FALSE(Game::IsPositionReachable(&mesh, 0, agent, { 7, 7, 0 }));
		CHECK_FALSE(Game::IsPositionReachable(&mesh, 1, { 1, 1, 0 }, { 101, 1, 0 }));
		CHECK(Game::IsPositionReachable(nullptr, 0, agent, { 7, 7, 0 }));
	}
	SUBCASE("closest reachable position") {
		const auto across = Game::ClosestReachablePosition(&mesh, 1, { 1, 1, 0 }, { 101, 1, 0 });
		CHECK(across.x == doctest::Approx(4.f));
		CHECK(Game::ClosestReachablePosition(&mesh, 0, { -50, 7, 0 }, { 3, 3, 0 }) == glm::vec3(-50, 7, 0));
		CHECK(Game::ClosestReachablePosition(nullptr, 0, agent, { 7, 7, 0 }) == glm::vec3(7, 7, 0));
	}
	SUBCASE("ball roll") {
		const auto blocked = Game::BallRollPosition(&mesh, 0, agent, { 13, 7, 0 });
		CHECK(blocked.x == doctest::Approx(4.f));
		CHECK(Game::BallRollPosition(&mesh, 0, agent, { 3, 1, 0 }) == glm::vec3(3, 1, 0));
		CHECK(Game::BallRollPosition(nullptr, 0, agent, { 13, 7, 0 }) == glm::vec3(13, 7, 0));
	}
	SUBCASE("distance to obstacle") {
		// The same wall the ball roll stops at (x 4), from the agent, along +x.
		const float blocked = Game::DistanceToObstacle(&mesh, 0, agent, { 1, 0, 0 });
		CHECK(blocked == doctest::Approx(glm::distance(agent, Game::BallRollPosition(&mesh, 0, agent, { 13, agent.y, agent.z }))));
		CHECK(blocked < 20.f);
		// A direction of any length is the same cast.
		CHECK(Game::DistanceToObstacle(&mesh, 0, agent, { 5, 0, 0 }) == doctest::Approx(blocked));
		// Nothing to cast along, a mesh that is not there, an agent off it.
		CHECK(Game::DistanceToObstacle(&mesh, 0, agent, { 0, 0, 0 }) == 0.f);
		CHECK(Game::DistanceToObstacle(nullptr, 0, agent, { 1, 0, 0 }) == Game::obstacleReach);
		CHECK(Game::DistanceToObstacle(&mesh, 0, { -500, -500, 0 }, { 1, 0, 0 }) == Game::obstacleReach);
	}
	SUBCASE("walking distance") {
		const float around = Game::WalkingDistance(&mesh, 0, agent, { 13, 7, 0 });
		CHECK(around > 14.f);
		CHECK(around < 17.f);
		CHECK(Game::WalkingDistance(&mesh, 1, { 1, 1, 0 }, { 101, 1, 0 }) == -1.f);
		CHECK(Game::WalkingDistance(nullptr, 0, agent, { 13, 7, 0 }) == doctest::Approx(12.f));
	}
}

TEST_CASE("a director spawn lands on the mesh within the scatter, or on its point") {
	const auto mesh = WallMesh();
	std::vector<float> draws;
	size_t next = 0;
	const auto unit = [&] { return next < draws.size() ? draws[next++] : 0.5f; };

	// The first try lands in the wall, at 6, 7, and is put on its nearest edge, which is reachable.
	draws = { 0.5f, 0.5f };
	const auto edge = Game::ScatterSpawn(mesh, 0, { 1, 2, 0 }, Game::spawnScatter, unit);
	CHECK(next == 2);
	CHECK(OnMesh(mesh, edge));
	CHECK(edge.x == doctest::Approx(4.f));
	CHECK(edge.y == doctest::Approx(7.f));

	// x first, then y, each 0..scatter along +x and +y.
	next = 0;
	draws = { 0.1f, 0.0f };
	const auto open = Game::ScatterSpawn(mesh, 0, { 0.5f, 0.5f, 0 }, Game::spawnScatter, unit);
	CHECK(open.x == doctest::Approx(1.5f));
	CHECK(open.y == doctest::Approx(0.5f));

	// A point off the mesh reaches no try: after eight tries (two draws each) it stays where it is.
	next = 0;
	draws.assign(16, 0.f);
	const auto stays = Game::ScatterSpawn(mesh, 0, { -40, -40, 0 }, Game::spawnScatter, unit);
	CHECK(next == 16);
	CHECK(stays == glm::vec3(-40, -40, 0));

	// A try that lands on another island is not reachable from the point.
	next = 0;
	draws = { 1.f, 0.f };
	const auto island = Game::ScatterSpawn(mesh, 1, { 1, 1, 0 }, 99.f, unit);
	CHECK(island.x < 10.f);
}

TEST_CASE("a director spawn passes over a try on top of a live creature") {
	const auto mesh = WallMesh();
	std::vector<float> draws;
	size_t next = 0;
	const auto unit = [&] { return next < draws.size() ? draws[next++] : 0.5f; };
	const glm::vec3 occupied(1.5f, 0.5f, 0.f);
	const auto isFree = [&](const glm::vec3& at) { return glm::distance(glm::vec2(at), glm::vec2(occupied)) - 2.f; };

	// The first try lands on the creature at 1.5, 0.5; the next one, 2 m further, does not.
	draws = { 0.1f, 0.0f, 0.3f, 0.0f };
	const auto beside = Game::ScatterSpawn(mesh, 0, { 0.5f, 0.5f, 0 }, Game::spawnScatter, unit, isFree);
	CHECK(next == 4);
	CHECK(beside.x == doctest::Approx(3.5f));
	CHECK(beside.y == doctest::Approx(0.5f));

	// Every try taken and the point too: the one with the most room, the point on a tie.
	next = 0;
	draws.assign(16, 0.f);
	draws[0] = 0.1f;
	const auto crowded = Game::ScatterSpawn(mesh, 0, { 0.5f, 0.5f, 0 }, Game::spawnScatter, unit,
		[](const glm::vec3&) { return -1.f; });
	CHECK(next == 16);
	CHECK(crowded.x == doctest::Approx(0.5f));

	// Without the test, the first reachable try as before.
	next = 0;
	draws = { 0.1f, 0.0f };
	CHECK(Game::ScatterSpawn(mesh, 0, { 0.5f, 0.5f, 0 }, Game::spawnScatter, unit).x == doctest::Approx(1.5f));
}

TEST_CASE("a director wave's spawns from neighbouring points do not stack") {
	const auto mesh = WallMesh();
	std::vector<float> draws;
	size_t next = 0;
	const auto unit = [&] { return next < draws.size() ? draws[next++] : 0.5f; };

	// One wave: each placement sees the ones placed before it, as Instance's director placement keeps them.
	std::vector<Game::SpawnFootprint> wave;
	const auto place = [&](const glm::vec3& point, float radius) {
		const auto placed = Game::ScatterSpawn(mesh, 0, point, Game::spawnScatter, unit,
			[&](const glm::vec3& at) { return Game::SpawnClearance(at, radius, wave); });
		wave.push_back({ placed, radius });
		return placed;
	};

	// The same draws from points 0.1 m apart put both 0.1 m apart (objects 88 and 92, play test 5)
	// unless the second passes over its first try.
	draws = { 0.1f, 0.0f, 0.1f, 0.0f, 0.3f, 0.0f };
	const auto first = place({ 0.5f, 0.5f, 0 }, 1.f);
	const auto second = place({ 0.6f, 0.5f, 0 }, 1.f);
	CHECK(first.x == doctest::Approx(1.5f));
	CHECK(next == 6);
	CHECK(second.x == doctest::Approx(3.6f));
	CHECK(glm::distance(glm::vec2(first), glm::vec2(second)) >= 2.f);

	CHECK(Game::IsClearOf({ 0, 0, 5 }, 1.f, { { { 2.f, 0, 0 }, 1.f } }));
	CHECK_FALSE(Game::IsClearOf({ 0, 0, 5 }, 1.f, { { { 1.9f, 0, 0 }, 1.f } }));
}

TEST_CASE("a director spawn with no clear try goes on its point when that is clear, else where there is most room") {
	const auto mesh = WallMesh();
	std::vector<float> draws;
	size_t next = 0;
	const auto unit = [&] { return next < draws.size() ? draws[next++] : 0.5f; };
	const glm::vec3 point(0.5f, 0.5f, 0.f);

	// Two creatures of radius 1 stand on the first try's line (wander point 73: Reparatrons 111 and 112
	// 0.45 m apart). Every try lands at x 1.5 or 2.5 on y 0.5; the point is clear of both.
	const std::vector<Game::SpawnFootprint> standing = { { { 1.5f, 0.5f, 0 }, 1.f }, { { 2.5f, 0.5f, 0 }, 1.f } };
	const auto room = [&](const glm::vec3& at) { return Game::SpawnClearance(at, 1.f, standing); };
	draws.assign(16, 0.f);
	for (size_t i = 0; i < 16; i += 2) {
		draws[i] = (i % 4) ? 0.2f : 0.1f;
	}
	const auto onPoint = Game::ScatterSpawn(mesh, 0, point, Game::spawnScatter, unit, [&](const glm::vec3& at) {
		return glm::distance(glm::vec2(at), glm::vec2(point)) < 0.01f ? 0.5f : room(at);
	});
	CHECK(next == 16);
	CHECK(onPoint.x == doctest::Approx(0.5f));

	// The point taken as well (by a creature right on it): the try with the most room.
	const std::vector<Game::SpawnFootprint> packed = { { { 0.5f, 0.5f, 0 }, 1.f }, { { 1.5f, 0.5f, 0 }, 1.f } };
	next = 0;
	const auto roomy = Game::ScatterSpawn(mesh, 0, point, Game::spawnScatter, unit,
		[&](const glm::vec3& at) { return Game::SpawnClearance(at, 1.f, packed); });
	CHECK(roomy.x == doctest::Approx(2.5f));

	CHECK(Game::SpawnClearance({ 0, 0, 5 }, 1.f, { { { 3.f, 0, 0 }, 1.f } }) == doctest::Approx(1.f));
	CHECK(Game::SpawnClearance({ 0, 0, 5 }, 1.f, { { { 1.5f, 0, 0 }, 1.f } }) == doctest::Approx(-0.5f));
	CHECK(Game::SpawnClearance({ 0, 0, 0 }, 1.f, {}) > 1e6f);
}

TEST_CASE("horde members sharing a spawner do not stack, and an uncrowded wave draws as before") {
	std::vector<float> draws;
	size_t next = 0;
	const auto unit = [&] { return next < draws.size() ? draws[next++] : 0.5f; };
	const glm::vec3 spawner(100.f, 100.f, 0.f);

	// Members 0 and 4 of a wave of 5 over 4 spawners (objects 555 and 559, 1.36 m apart): the second's
	// first try lands on the first, its next one is clear.
	std::vector<Game::SpawnFootprint> wave;
	const auto place = [&](float radius) {
		const auto placed = Game::HordeSpawn(nullptr, 0, spawner, 2.f, unit,
			[&](const glm::vec3& at) { return Game::SpawnClearance(at, radius, wave); });
		wave.push_back({ placed, radius });
		return placed;
	};
	draws = { 0.5f, 0.5f, 0.6f, 0.6f, 0.0f, 0.0f };
	const auto first = place(1.06f);
	CHECK(next == 2);
	CHECK(first == spawner);
	const auto second = place(1.06f);
	CHECK(next == 6);
	CHECK(glm::distance(glm::vec2(first), glm::vec2(second)) >= 2.12f);

	// No test: one try, the same two draws as before.
	next = 0;
	draws = { 1.f, 0.f };
	const auto plain = Game::HordeSpawn(nullptr, 0, spawner, 2.f, unit);
	CHECK(next == 2);
	CHECK(plain == glm::vec3(102.f, 98.f, 0.f));

	// Never clear: the try with the most room.
	next = 0;
	draws.assign(2 * Game::spawnScatterTries, 0.5f);
	draws[2] = draws[3] = 1.f;
	const std::vector<Game::SpawnFootprint> big = { { spawner, 5.f } };
	const auto crowded = Game::HordeSpawn(nullptr, 0, spawner, 2.f, unit,
		[&](const glm::vec3& at) { return Game::SpawnClearance(at, 1.f, big); });
	CHECK(next == 2 * Game::spawnScatterTries);
	CHECK(glm::distance(glm::vec2(crowded), glm::vec2(spawner)) > 2.f);
}

TEST_CASE("a horde try the mesh puts on another island is refused") {
	const auto mesh = WallMesh();
	std::vector<float> draws;
	size_t next = 0;
	const auto unit = [&] { return next < draws.size() ? draws[next++] : 0.5f; };

	// Layer 1: islands at 0..4 and 100..104. The first try (+99 m) lands on the far one, the next on the
	// spawner.
	const glm::vec3 spawner(3.f, 1.f, 0.f);
	draws = { 1.f, 0.5f, 0.5f, 0.5f };
	const auto placed = Game::HordeSpawn(&mesh, 1, spawner, 99.f, unit);
	CHECK(next == 4);
	CHECK(placed.x < 10.f);
	CHECK(OnMesh(mesh, placed, 1));

	// Every try on the far island: the spawner itself.
	next = 0;
	draws.assign(2 * Game::spawnScatterTries, 1.f);
	for (size_t i = 1; i < draws.size(); i += 2) {
		draws[i] = 0.5f;
	}
	CHECK(Game::HordeSpawn(&mesh, 1, spawner, 99.f, unit) == spawner);

	// A try on the spawner's own island is put on the mesh and kept.
	next = 0;
	draws = { 0.5f, 0.5f };
	const auto near = Game::HordeSpawn(&mesh, 1, spawner, 2.f, unit);
	CHECK(next == 2);
	CHECK(OnMesh(mesh, near, 1));
}

TEST_CASE("a horde spawner off the mesh puts a try on it only when the mesh is near") {
	const auto mesh = WallMesh();
	std::vector<float> draws;
	size_t next = 0;
	const auto unit = [&] { return next < draws.size() ? draws[next++] : 0.5f; };

	// Layer 1's islands are 0..4 and 100..104. A spawner at x=50 is off the mesh: a try drawn there
	// (no scatter) is 46 m from the nearest polygon and stays where it was drawn.
	const glm::vec3 farOff(50.f, 2.f, 0.f);
	REQUIRE_FALSE(mesh.Locate(farOff, 1, NavMesh::defaultProjectDistance).has_value());
	draws = { 0.5f, 0.5f };
	CHECK(Game::HordeSpawn(&mesh, 1, farOff, 10.f, unit) == farOff);

	// A spawner at x=20 is off the mesh too, but a try drawn 8 m nearer the island (x=12) is within
	// defaultProjectDistance of it and is put on the mesh.
	const glm::vec3 nearOff(20.f, 2.f, 0.f);
	REQUIRE_FALSE(mesh.Locate(nearOff, 1, NavMesh::defaultProjectDistance).has_value());
	next = 0;
	draws = { 0.1f, 0.5f };
	const auto placed = Game::HordeSpawn(&mesh, 1, nearOff, 10.f, unit);
	CHECK(next == 2);
	CHECK(OnMesh(mesh, placed, 1));
	CHECK(placed.x < 5.f);
}

TEST_CASE("a jump comes down on the mesh: stepped back until mesh is within 3 m, then on that spot of the mesh (0xa15240)") {
	const auto mesh = WallMesh();
	// The field ends at x 14: 6 m beyond, stepped back 0.2 at a time to the first point 3 m from it, which
	// lands on the mesh's own spot closest to it, on the edge.
	const auto landed = Game::LandOnMesh(&mesh, 0, { 1, 7, 0 }, { 20, 7, 0 });
	REQUIRE(landed.has_value());
	CHECK(landed->x == doctest::Approx(14.f).epsilon(0.01));
	CHECK(landed->y == doctest::Approx(7.f));
	const auto spot = mesh.Locate(*landed, 0, 0.5f);
	REQUIRE(spot.has_value());
	CHECK(spot->distance < 0.01f);
	// On the mesh already: kept.
	CHECK(Game::LandOnMesh(&mesh, 0, { 1, 7, 0 }, { 2, 2, 0 }) == glm::vec3(2, 2, 0));
	// No mesh: the target.
	CHECK(Game::LandOnMesh(nullptr, 0, { 1, 7, 0 }, { 20, 7, 0 }) == glm::vec3(20, 7, 0));
	// No mesh anywhere along the way: no landing, so no jump.
	CHECK_FALSE(Game::LandOnMesh(&mesh, 0, { 60, 60, 0 }, { 80, 60, 0 }).has_value());
	// The last 0.2 m before the start is never tried: from 2.9 m off the field's edge to 3.1 m beyond, the
	// nearest point tried is 3.2 m off it, so nothing, although the start has mesh within 3 m.
	CHECK_FALSE(Game::LandOnMesh(&mesh, 0, { 16.9f, 7, 0 }, { 20, 7, 0 }).has_value());
	CHECK(Game::LandOnMesh(&mesh, 0, { 16.5f, 7, 0 }, { 20, 7, 0 }).has_value());
	// A huge distance ends after landingMaxSteps steps instead of stalling.
	CHECK_FALSE(Game::LandOnMesh(&mesh, 0, { 1e7f, 60, 0 }, { 2e7f, 60, 0 }).has_value());
}
