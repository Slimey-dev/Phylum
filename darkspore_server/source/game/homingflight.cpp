
// Include
#include "homingflight.h"

#include <algorithm>
#include <cmath>

// Game
namespace Game {
	namespace {
		// `from` turned towards `to` by at most `angle` radians; both are unit vectors.
		glm::vec3 TurnTowards(const glm::vec3& from, const glm::vec3& to, float angle) {
			const float cosine = std::clamp(glm::dot(from, to), -1.f, 1.f);
			const float between = std::acos(cosine);
			if (between <= angle || between < 1e-5f) {
				return to;
			}

			// The part of `to` at a right angle to `from`. Facing straight away has none: any side does.
			glm::vec3 side = to - from * cosine;
			if (glm::dot(side, side) < 1e-10f) {
				side = std::abs(from.z) < 0.9f ? glm::cross(from, glm::vec3(0, 0, 1)) : glm::cross(from, glm::vec3(1, 0, 0));
			}
			side = glm::normalize(side);
			return glm::normalize(from * std::cos(angle) + side * std::sin(angle));
		}
	}

	glm::vec3 SteerHoming(HomingState& state, const glm::vec3& velocity, const glm::vec3& toTarget, float speed, float delay,
		float turnRate, float deltaTime) {
		glm::vec3 current = velocity;
		glm::vec3 wanted = toTarget;

		if (delay > 0) {
			state.timer += deltaTime;
			if (state.timer > delay) {
				state.timer -= delay;
				if (state.paused) {
					// The hang is over: aim at the target as it is now and go at once.
					state.direction = toTarget;
					state.paused = false;
					current = toTarget * speed;
				} else {
					state.paused = true;
				}
			} else {
				wanted = state.direction;
			}

			if (state.paused) {
				speed = kHomingPausedSpeed;
			}
		}

		if (turnRate <= 0) {
			turnRate = kHomingDefaultTurnRate;
		}

		if (glm::dot(wanted, wanted) < 1e-10f) {
			return current;
		}
		const glm::vec3 heading = glm::dot(current, current) > 1e-12f ? glm::normalize(current) : wanted;
		return TurnTowards(heading, wanted, turnRate * deltaTime) * speed;
	}
}
