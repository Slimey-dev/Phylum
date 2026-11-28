// Include
#include "pursuit.h"

#include <algorithm>
#include <cmath>

// Game
namespace Game {
	namespace {
		// A target this close to where the goal was sent from has not moved: an arrived agent is sent
		// nothing new, or it got the same goal (and a whole new walk command) on every think.
		constexpr float stillDistance = 0.05f;
		// Within this two distances are the same (another gambit with another range is not).
		constexpr float sameDistance = 0.001f;

		float GroundDistance(const glm::vec3& a, const glm::vec3& b) {
			return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
		}

		// From the target toward the agent across the ground; straight up the Y axis (the game's
		// forward) when the agent stands on the target's centre.
		glm::vec3 Away(const glm::vec3& agent, const glm::vec3& target) {
			const glm::vec2 away(agent.x - target.x, agent.y - target.y);
			const float length = glm::length(away);
			return length > 0.0001f ? glm::vec3(away / length, 0.f) : glm::vec3(0.f, 1.f, 0.f);
		}

		glm::vec3 Turn(const glm::vec3& direction, float radians) {
			const float c = std::cos(radians);
			const float s = std::sin(radians);
			return { direction.x * c - direction.y * s, direction.x * s + direction.y * c, 0.f };
		}

		// How far from the target across the ground the goal is, so the centres are `distance` apart in
		// 3D (less insideReach) with the agent at its height: a walk keeps its height above the mesh,
		// and the mesh floats about 0.4 above the ground heroes report, so across the ground alone a
		// melee mob would stop out of reach of a hero. None when the height alone is more than that.
		float AcrossGround(float distance, float height) {
			const float reach = std::max(distance - Pursuit::insideReach, 0.f);
			return std::sqrt(std::max(reach * reach - height * height, 0.f));
		}
	}

	std::optional<glm::vec3> Pursuit::Next(uint32_t targetId, const glm::vec3& agent, const glm::vec3& target,
		float distance, float spread, bool walking, uint64_t nowMs) {
		const bool same = targetId != 0 && targetId == mTargetId;
		// A mob keeps to the line it comes in on, as MoveToRange does; a pet keeps its slot.
		glm::vec3 bearing = mBearing;
		if (spread == 0.f) {
			bearing = Away(agent, target);
		} else if (!same) {
			bearing = Turn(Away(agent, target), spread);
		}
		const glm::vec3 goal = target + bearing * AcrossGround(std::max(distance, 0.f), agent.z - target.z);

		bool retried = false;
		if (same) {
			if (nowMs < mSentMs + resendMilliseconds) {
				return std::nullopt;
			}
			const float moved = GroundDistance(mSentTarget, target);
			const bool newDistance = std::abs(distance - mSentDistance) > sameDistance;
			if (walking) {
				if (moved < resendDistance && !newDistance) {
					return std::nullopt;
				}
			} else {
				// Standing: arrived, or its walk ended short of the goal.
				const bool away = GroundDistance(agent, goal) > arrivedDistance;
				if (moved < stillDistance && !newDistance && !away) {
					return std::nullopt;
				}
				// It stands where it stood when the goal was sent, and the goal is about the same: that
				// walk got nowhere.
				const bool nowhere = GroundDistance(agent, mSentFrom) < stillDistance && GroundDistance(goal, mSentGoal) < resendDistance;
				if (nowhere && mRetried) {
					return std::nullopt;
				}
				retried = nowhere;
			}
		}

		mTargetId = targetId;
		mBearing = bearing;
		mSentTarget = target;
		mSentGoal = goal;
		mSentFrom = agent;
		mSentDistance = distance;
		mSentMs = nowMs;
		mRetried = retried;
		return goal;
	}

	void Pursuit::Reset() {
		mTargetId = 0;
		mSentMs = 0;
		mRetried = false;
	}

	uint32_t Pursuit::GetTargetId() const {
		return mTargetId;
	}

	const glm::vec3& Pursuit::GetBearing() const {
		return mBearing;
	}
}
