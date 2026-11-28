#ifndef _GAME_NAVIGATION_HEADER
#define _GAME_NAVIGATION_HEADER

// Include
#include "navmesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// Game
namespace Game {
	// Where creatures can walk, answered on the level's navmesh as the client answers it on its own
	// copy (docs/sync.md, item 7). Every function takes the mesh as a pointer: a level without one
	// (or a self-check) passes nullptr, and each says what it gives then. None of them stands a walker
	// still for want of a mesh: a walk falls back to the straight line.

	// How far the client's queries look for the mesh: 0x9e8930 is called with no distance (0), which
	// INFERRED means any distance. Far beyond every level.
	constexpr float navAnyDistance = 1000.f;

	// How a walk was planned.
	enum class WalkRoute : uint8_t {
		Mesh,      // along the corners of the mesh
		NoMesh,    // the level has none: straight
		OffMesh,   // the walker is further than NavMesh::defaultProjectDistance from its layer: straight
		NoPath,    // the search gave up (or found no spot of the island at all): straight
	};
	const char* WalkRouteName(WalkRoute route);

	struct WalkPlan {
		// From where the walker is (first) to where it stops (last). One point is a walk of no length.
		std::vector<glm::vec3> points;
		WalkRoute route = WalkRoute::NoMesh;
		uint32_t layer = 0;
		// How far the goal was from the walker's island, sideways (0 when on it).
		float goalOffMesh = 0;
	};

	// Plans an NPC's walk from `from` toward `goal`, stopping `stop` short of the goal, as the
	// client's mover would walk it: on the layer for its footprint radius (0x9e6160), from the closest
	// spot of its layer to the closest spot of the same island to the goal (CreatePolylinePath
	// 0x9f58e0: GetClosestArea, GetClosestReachableArea), at any distance, along the corners between
	// them. The walker first steps onto the mesh if it stands off it. Heights keep the walker's own
	// height above the mesh: the mesh floats about 0.4 above the ground the heroes report.
	WalkPlan PlanWalk(const NavMesh* mesh, float footprintRadius, const glm::vec3& from, const glm::vec3& goal, float stop);

	// nLocomotion.GetClosestPosition (0xa0a1f0 -> 0x9e8d50 -> 0x9e8930): the closest spot on the
	// agent's layer, at any distance. GetClosestPositionFromPoint (0xa0a2c0 -> 0x9e8dc0) asks on
	// NavMesh::LayerForPoint. Nothing without a mesh.
	std::optional<glm::vec3> ClosestPosition(const NavMesh* mesh, uint32_t layer, const glm::vec3& point);

	// nLocomotion.IsPositionReachable (0xa0a450 -> 0x9e91a0, tolerance 0.01): the point is on the
	// mesh within the tolerance, on the island of the agent's spot. True without a mesh.
	bool IsPositionReachable(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point,
		float tolerance = 0.01f);

	// nLocomotion.GetClosestReachablePosition (0xa0a540 -> 0x9e9300): the closest spot to the point on
	// the agent's island; the agent's own position when the agent is not on the mesh. The point itself
	// without a mesh.
	glm::vec3 ClosestReachablePosition(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point);

	// nLocomotion.FindBallRollPosition (0xa0a600 -> 0x9e8e60 with "stop where blocked" on): the point
	// when the straight line from the agent gets there on the mesh, else the last spot it reaches. The
	// point itself without a mesh, or when the agent is off it.
	glm::vec3 BallRollPosition(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point);

	// nLocomotion.WalkingDistance (0xa0a970 -> 0x9e69b0, at most 150): the length of the walk on the
	// mesh, -1 when there is none or it is longer. The straight distance without a mesh.
	constexpr float walkingDistanceLimit = 150.f;
	float WalkingDistance(const NavMesh* mesh, uint32_t layer, const glm::vec3& agent, const glm::vec3& point);

	// Where the director puts a spawned creature (SpawnCreature 0x9fe7d0 -> 0x9fb180): up to 8 tries of
	// the point moved by unit() * scatter along +x and along +y (0x9fe816 passes 10), each put on the
	// creature's layer (0x9eac50) and kept when it is reachable from the point (0x9eaf30, tolerance
	// 0.01); the point itself when no try is. The client also drops a try whose box (0.4 of the noun's
	// extents) its physics finds blocked (an overlap query on the world, 0x9bc6e0's vtable +0x58); the
	// server has no physics, so isFree stands in for it: a try it refuses is passed over, and when every
	// reachable try was refused the first of them is used. INFERRED: whether the client's query sees
	// creatures is not known; the server's stand-in refuses a try on top of a live one.
	constexpr float spawnScatter = 10.f;
	constexpr int spawnScatterTries = 8;
	glm::vec3 ScatterSpawn(const NavMesh& mesh, uint32_t layer, const glm::vec3& point, float scatter,
		const std::function<float()>& unit, const std::function<bool(const glm::vec3&)>& isFree = {});

	// Where a creature stands, or is about to, and its footprint radius.
	struct SpawnFootprint {
		glm::vec3 position {};
		float radius = 0;
	};
	// Whether a creature of this radius at `at` overlaps none of them: in 2D, closer than the sum of the
	// two radii. INFERRED: the server's stand-in for isFree above.
	bool IsClearOf(const glm::vec3& at, float radius, const std::vector<SpawnFootprint>& others);
}

#endif
