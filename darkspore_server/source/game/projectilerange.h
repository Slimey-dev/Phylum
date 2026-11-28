#ifndef _GAME_PROJECTILERANGE_HEADER
#define _GAME_PROJECTILERANGE_HEADER

// Include
#include <glm/glm.hpp>

// Game
namespace Game {
	// Range left at or below this counts as spent. The step that reaches the end of the range is
	// scaled to the range left and added in float, and about a third of the time the rounding leaves
	// a few 1e-6 m (up to about 3.5e-5 seen at coordinates of 200-900). A later step scaled to that
	// rest is below half an ulp of the position, so the shot can never fly it: without this it sat
	// at its range end for ever, its script never reached the miss, and a creature walking onto the
	// spot was hit by it (play test 2026-11-28 evening, shots of dead Zelems 390, 400 and 428).
	// The client's own wait (0xa08a50) keeps a running path length and ends on remaining <= 0, and
	// its mover (0xa2fc20) has no range clamp, so it never meets the rest. The size is the server's
	// choice (INFERRED), far below anything a player could see.
	constexpr float kProjectileRangeTolerance = 1e-3f;

	// The range a shot fired from `start` with `range` has left at `position`: 0 once it is spent.
	// A range of 0 or less is no limit for the flight (see ProjectileStep), and reports 0 here.
	float ProjectileRangeLeft(float range, const glm::vec3& start, const glm::vec3& position);

	struct ProjectileStepResult {
		glm::vec3 movement {};
		float rangeLeft = 0;
		// The step ends at the range: a contact at or past rangeLeft along it is a miss.
		bool reachesRange = false;
	};

	// One tick's move of a shot: `movement` cut to what is left of its range.
	ProjectileStepResult ProjectileStep(float range, const glm::vec3& start, const glm::vec3& position, glm::vec3 movement);
}

#endif
