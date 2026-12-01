#ifndef _GAME_PATHCUT_HEADER
#define _GAME_PATHCUT_HEADER

// Include
#include <glm/glm.hpp>

#include <span>
#include <vector>

// Game
namespace Game {
	// A box standing on the ground, seen from above: its centre, half its size along its own x and y,
	// and its turn about z (radians). Heights are not looked at.
	struct GroundBox {
		glm::vec3 centre {};
		glm::vec2 halfExtents {};
		float yaw = 0;
	};

	// Whether a point is within `radius` of the box, across the ground.
	bool IsNearBox(const GroundBox& box, const glm::vec3& point, float radius);

	// Cuts a path (corners, from where the walker is) where it first comes within `radius` of any of the
	// boxes, across the ground: a walker of that footprint stops against the box, as a hero stops against
	// a closed horde door. Only the client's physics keeps heroes behind a closed door; the doors are not in
	// the navmesh, every other block is a hole of it. INFERRED: that the hero stops there, at its footprint.
	// A path that never comes that close is kept; one that starts that close and leads deeper is cut to its
	// start. Gives whether it cut. `releaseDepth` above 0: a walker that starts more than that inside a grown
	// box (it stood in the doorway when the door closed, not against it) is not held by that box on its
	// first leg, so it walks out whichever way its path leads (NPC walks; INFERRED, the client's physics
	// pushes such a creature out of the door).
	bool CutPathAtBoxes(std::vector<glm::vec3>& path, std::span<const GroundBox> boxes, float radius, float releaseDepth = 0.f);
	// The releaseDepth of NPC walks (NPC_DOOR_CUT). INFERRED: a walker the cut stopped stands on the grown
	// box's face (depth 0), so anything a quarter metre in was inside the door when it closed.
	constexpr float npcDoorReleaseDepth = 0.25f;
}

#endif
