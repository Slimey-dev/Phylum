// Include
#include "navigation.h"
#include "walktimer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

// Game
namespace Game {
	namespace {
		bool HasMesh(const NavMesh* mesh) {
			return mesh != nullptr && mesh->IsLoaded();
		}

		float Sideways(const glm::vec3& a, const glm::vec3& b) {
			return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
		}
	}

	const char* WalkRouteName(WalkRoute route) {
		switch (route) {
			case WalkRoute::Mesh: return "mesh";
			case WalkRoute::NoMesh: return "nomesh";
			case WalkRoute::OffMesh: return "offmesh";
			case WalkRoute::NoPath: return "nopath";
		}
		return "?";
	}

	WalkPlan PlanWalk(const NavMesh* mesh, float footprintRadius, const glm::vec3& from, const glm::vec3& goal, float stop) {
		WalkPlan plan;
		// Never a walker held still for want of a route: the straight line, as before the mesh.
		const auto straight = [&](WalkRoute route) {
			plan.route = route;
			plan.points = { from, goal };
			StopShortOnPath(plan.points, goal, stop);
			return plan;
		};

		if (!HasMesh(mesh)) {
			return straight(WalkRoute::NoMesh);
		}

		plan.layer = mesh->LayerForRadius(footprintRadius);
		const auto start = mesh->Locate(from, plan.layer, NavMesh::defaultProjectDistance);
		if (!start) {
			return straight(WalkRoute::OffMesh);
		}
		// The goal on the walker's own island (GetClosestReachableArea 0xa41e10): a goal off the mesh,
		// such as a random wander point or a spot beside a ledge, ends at the closest spot it can reach.
		// One further than 10 m from the island too (across a chasm, past a teleporter), at any distance:
		// the straight line went through walls or out over the void, where no client's mover can go.
		// INFERRED: what the client's mover does past 10 m is not known; it cannot get closer than that.
		auto end = mesh->Locate(goal, plan.layer, NavMesh::defaultProjectDistance, start->island);
		if (!end) {
			end = mesh->Locate(goal, plan.layer, navAnyDistance, start->island);
			if (!end) {
				return straight(WalkRoute::NoPath);
			}
		}
		plan.goalOffMesh = end->distance;

		auto corners = mesh->FindPath(start->position, end->position, plan.layer);
		if (corners.empty()) {
			return straight(WalkRoute::NoPath);
		}

		// The walker keeps its height above the mesh along the way (the mesh's slopes, its offset).
		const float lift = from.z - start->position.z;
		for (auto& corner : corners) {
			corner.z += lift;
		}
		// From where it stands: onto the mesh first when it is beside it, else its own spot.
		if (Sideways(from, corners.front()) > 0.01f) {
			corners.insert(corners.begin(), from);
		} else {
			corners.front() = from;
		}

		plan.points = std::move(corners);
		plan.route = WalkRoute::Mesh;
		StopShortOnPath(plan.points, goal, stop);
		return plan;
	}

	std::optional<glm::vec3> LandOnMesh(const NavMesh* mesh, uint32_t layer, const glm::vec3& start, const glm::vec3& target) {
		if (!HasMesh(mesh)) {
			return target;
		}
		// 0xa15240: a test at the target, then one every landingStep back toward the start for as long as
		// the next step is still short of it, so the last 0.2 m before the start is never tried. Counted in
		// whole steps, so a huge distance cannot stall a float counter (INFERRED cap: no shipped jump comes
		// near landingMaxSteps * landingStep).
		const float length = Sideways(start, target);
		for (int step = 0; step < landingMaxSteps; ++step) {
			const float back = static_cast<float>(step) * landingStep;
			if (step > 0 && !(back + landingStep < length)) {
				break;
			}
			const auto point = length > 0 ? target + (start - target) * (back / length) : target;
			if (const auto spot = mesh->Locate(point, layer, landingReach)) {
				// The spot on the mesh the test found is the landing (0xa15240 copies the test's output point
				// to the land point, +0x1b8), across the ground. INFERRED, a deliberate deviation: 0xa15240 copies
				// the output point's height too, but the height here stays the stepped point's, because the mesh
				// lies about 0.4 m above the ground the stamps report (as PlanWalk keeps it). Also a deviation:
				// 0xa15240 steps along the 3D direction and length, this across the ground (the ends are both
				// taken on the ground, so the two differ only on slopes).
				return glm::vec3(spot->position.x, spot->position.y, point.z);
			}
			if (length <= 0) {
				break;
			}
		}
		return std::nullopt;
	}

	std::optional<glm::vec3> ClosestPosition(const NavMesh* mesh, uint32_t layer, const glm::vec3& point) {
		if (!HasMesh(mesh)) {
			return std::nullopt;
		}
		return mesh->Project(point, layer, navAnyDistance);
	}

	bool IsPositionReachable(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point, float tolerance) {
		if (!HasMesh(mesh)) {
			return true;
		}
		return mesh->IsReachable(agent, point, layer, tolerance);
	}

	glm::vec3 ClosestReachablePosition(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point) {
		if (!HasMesh(mesh)) {
			return point;
		}
		// 0x9e9300 starts from the agent's own position and keeps it when the point finds nothing.
		const auto start = mesh->Locate(agent, layer, NavMesh::defaultProjectDistance);
		if (!start) {
			return agent;
		}
		const auto found = mesh->Locate(point, layer, navAnyDistance, start->island);
		return found ? found->position : agent;
	}

	glm::vec3 BallRollPosition(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point) {
		if (!HasMesh(mesh)) {
			return point;
		}
		const auto walk = mesh->WalkLine(agent, point, layer);
		if (walk.polygon == NavMesh::noPolygon || walk.reachedEnd) {
			return point;
		}
		return walk.point;
	}

	float DistanceToObstacle(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& direction) {
		const float length = glm::length(direction);
		// Not a number either: nothing to cast along.
		if (!(length > 0.f) || !std::isfinite(length)) {
			return 0.f;
		}
		if (!HasMesh(mesh)) {
			return obstacleReach;
		}
		const auto walk = mesh->WalkLine(agent, agent + direction / length * obstacleReach, layer);
		if (walk.polygon == NavMesh::noPolygon || walk.reachedEnd) {
			return obstacleReach;
		}
		return glm::distance(agent, walk.point);
	}

	float WalkingDistance(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point) {
		if (!HasMesh(mesh)) {
			return glm::distance(agent, point);
		}
		const auto path = mesh->FindPath(agent, point, layer);
		if (path.empty()) {
			return -1.f;
		}
		const float length = NavMesh::PathLength(path);
		return length > walkingDistanceLimit ? -1.f : length;
	}

	glm::vec3 ScatterSpawn(const NavMesh& mesh, uint32_t layer, const glm::vec3& point, float scatter,
		const std::function<float()>& unit, const std::function<float(const glm::vec3&)>& clearance) {
		std::vector<glm::vec3> refused;
		for (int attempt = 0; attempt < spawnScatterTries; ++attempt) {
			// x first, then y, as 0x9fb180 draws them.
			const float x = unit() * scatter;
			const float y = unit() * scatter;
			const auto placed = mesh.Locate(point + glm::vec3(x, y, 0.f), layer, navAnyDistance);
			if (placed && mesh.IsReachable(point, placed->position, layer, 0.01f)) {
				if (!clearance || clearance(placed->position) >= 0.f) {
					return placed->position;
				}
				refused.push_back(placed->position);
			}
		}

		if (!clearance) {
			return point;
		}
		glm::vec3 best = point;
		float bestRoom = clearance(point);
		for (const auto& candidate : refused) {
			if (bestRoom >= 0.f) {
				break;
			}
			if (const float room = clearance(candidate); room > bestRoom) {
				best = candidate;
				bestRoom = room;
			}
		}
		return best;
	}

	glm::vec3 HordeSpawn(const NavMesh* mesh, uint32_t layer, const glm::vec3& point, float scatter,
		const std::function<float()>& unit, const std::function<float(const glm::vec3&)>& clearance) {
		std::optional<glm::vec3> best;
		float bestRoom = 0.f;
		// A try put on the mesh must stay on the spawner's island, as ScatterSpawn's do, or a member on a
		// ledge below could never reach the players and the wave (which gates the boss) would never end.
		// Only checked when the spawner itself is on the mesh; else every try would be refused.
		const bool gate = HasMesh(mesh) && mesh->Locate(point, layer, NavMesh::defaultProjectDistance).has_value();
		for (int attempt = 0; attempt < spawnScatterTries; ++attempt) {
			const float x = (unit() * 2.f - 1.f) * scatter;
			const float y = (unit() * 2.f - 1.f) * scatter;
			glm::vec3 placed = point + glm::vec3(x, y, 0.f);
			if (HasMesh(mesh)) {
				// With the spawner off the mesh its island is not known, so a try is put on the mesh only
				// within defaultProjectDistance; further, it stays where it was drawn (as every member
				// stood before members were put on the mesh) rather than on the nearest polygon of
				// another floor or island.
				const float reach = gate ? navAnyDistance : NavMesh::defaultProjectDistance;
				if (const auto located = mesh->Locate(placed, layer, reach)) {
					if (gate && !mesh->IsReachable(point, located->position, layer, 0.01f)) {
						continue;
					}
					placed = located->position;
				}
			}
			if (!clearance) {
				return placed;
			}
			const float room = clearance(placed);
			if (room >= 0.f) {
				return placed;
			}
			if (!best || room > bestRoom) {
				best = placed;
				bestRoom = room;
			}
		}
		return best.value_or(point);
	}

	float SpawnClearance(const glm::vec3& at, float radius, const std::vector<SpawnFootprint>& others) {
		float room = std::numeric_limits<float>::max();
		for (const auto& other : others) {
			room = std::min(room, glm::distance(glm::vec2(other.position), glm::vec2(at)) - (radius + other.radius));
		}
		return room;
	}

	bool IsClearOf(const glm::vec3& at, float radius, const std::vector<SpawnFootprint>& others) {
		for (const auto& other : others) {
			if (glm::distance(glm::vec2(other.position), glm::vec2(at)) < radius + other.radius) {
				return false;
			}
		}
		return true;
	}
}
