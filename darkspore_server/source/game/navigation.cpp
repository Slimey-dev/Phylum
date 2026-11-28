// Include
#include "navigation.h"
#include "walktimer.h"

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
		const std::function<float()>& unit, const std::function<bool(const glm::vec3&)>& isFree) {
		std::optional<glm::vec3> firstReachable;
		for (int attempt = 0; attempt < spawnScatterTries; ++attempt) {
			// x first, then y, as 0x9fb180 draws them.
			const float x = unit() * scatter;
			const float y = unit() * scatter;
			const auto placed = mesh.Locate(point + glm::vec3(x, y, 0.f), layer, navAnyDistance);
			if (placed && mesh.IsReachable(point, placed->position, layer, 0.01f)) {
				if (!isFree || isFree(placed->position)) {
					return placed->position;
				}
				if (!firstReachable) {
					firstReachable = placed->position;
				}
			}
		}
		return firstReachable.value_or(point);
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
