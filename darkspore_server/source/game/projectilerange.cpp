
// Include
#include "projectilerange.h"

#include <algorithm>

// Game
namespace Game {
	float ProjectileRangeLeft(float range, const glm::vec3& start, const glm::vec3& position) {
		const float left = range - glm::length(position - start);
		return left > kProjectileRangeTolerance ? left : 0.f;
	}

	ProjectileStepResult ProjectileStep(float range, const glm::vec3& start, const glm::vec3& position, glm::vec3 movement) {
		ProjectileStepResult result;
		result.rangeLeft = ProjectileRangeLeft(range, start, position);

		const float step = glm::length(movement);
		result.reachesRange = range > 0 && step >= result.rangeLeft;
		if (result.reachesRange && step > 0) {
			movement *= result.rangeLeft / step;
		}

		result.movement = movement;
		return result;
	}
}
