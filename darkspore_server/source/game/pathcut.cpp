// Include
#include "pathcut.h"

#include <algorithm>
#include <cmath>
#include <limits>

// Game
namespace Game {
	namespace {
		// The point in the box's own frame (x along its half extent x, y along its y), across the ground.
		glm::vec2 ToBox(const GroundBox& box, const glm::vec3& point) {
			const glm::vec2 offset(point.x - box.centre.x, point.y - box.centre.y);
			const float c = std::cos(box.yaw);
			const float s = std::sin(box.yaw);
			return { offset.x * c + offset.y * s, -offset.x * s + offset.y * c };
		}

		// The first share t in [0, 1] of the leg a -> b (in the box's frame) at which it enters the box
		// grown by `radius` on every side (a rectangle with square corners: a little more than the rounded
		// one, INFERRED either way), or none.
		bool FirstEntry(const glm::vec2& a, const glm::vec2& b, const glm::vec2& half, float& t) {
			float enter = 0.f;
			float leave = 1.f;
			const glm::vec2 leg = b - a;
			for (int axis = 0; axis < 2; ++axis) {
				const float low = -half[axis];
				const float high = half[axis];
				if (std::abs(leg[axis]) < 1e-6f) {
					if (a[axis] < low || a[axis] > high) {
						return false;
					}
					continue;
				}
				float t0 = (low - a[axis]) / leg[axis];
				float t1 = (high - a[axis]) / leg[axis];
				if (t0 > t1) {
					std::swap(t0, t1);
				}
				enter = std::max(enter, t0);
				leave = std::min(leave, t1);
				if (enter > leave) {
					return false;
				}
			}
			t = enter;
			return true;
		}
	}

	bool IsNearBox(const GroundBox& box, const glm::vec3& point, float radius) {
		const auto local = ToBox(box, point);
		return std::abs(local.x) <= box.halfExtents.x + radius && std::abs(local.y) <= box.halfExtents.y + radius;
	}

	bool CutPathAtBoxes(std::vector<glm::vec3>& path, std::span<const GroundBox> boxes, float radius, float releaseDepth) {
		if (path.empty() || boxes.empty()) {
			return false;
		}
		// How far outside the grown box a point is (below 0: inside).
		const auto outside = [radius](const GroundBox& box, const glm::vec3& point) {
			const auto local = ToBox(box, point);
			return std::max(std::abs(local.x) - box.halfExtents.x - radius, std::abs(local.y) - box.halfExtents.y - radius);
		};
		// Boxes the walker already stands against: a walk further into one goes nowhere; one that leads
		// away from it is not held by it on that first leg.
		std::vector<bool> against(boxes.size(), false);
		for (size_t b = 0; b < boxes.size(); ++b) {
			const float depth = -outside(boxes[b], path.front());
			if (depth < 0.f) {
				continue;
			}
			if (releaseDepth > 0.f && depth > releaseDepth) {
				// Inside the door, not against it: out by its path, whichever face that leaves by.
				against[b] = true;
				continue;
			}
			// Away: along the face it is nearest, the first leg goes no deeper (out of that face, or along
			// it: a hero touching a door may walk beside it).
			bool away = false;
			if (path.size() >= 2) {
				const auto local = ToBox(boxes[b], path.front());
				const auto leg = ToBox(boxes[b], path[1]) - local;
				const glm::vec2 grown = boxes[b].halfExtents + glm::vec2(radius);
				const int axis = std::abs(local.x) - grown.x > std::abs(local.y) - grown.y ? 0 : 1;
				away = leg[axis] * local[axis] >= 0.f;
			}
			if (!away) {
				path.resize(1);
				return true;
			}
			against[b] = true;
		}

		for (size_t i = 0; i + 1 < path.size(); ++i) {
			float best = std::numeric_limits<float>::max();
			for (size_t b = 0; b < boxes.size(); ++b) {
				if (i == 0 && against[b]) {
					continue;
				}
				float t = 0;
				const glm::vec2 grown = boxes[b].halfExtents + glm::vec2(radius);
				if (FirstEntry(ToBox(boxes[b], path[i]), ToBox(boxes[b], path[i + 1]), grown, t)) {
					best = std::min(best, t);
				}
			}
			if (best <= 1.f) {
				const auto cut = path[i] + (path[i + 1] - path[i]) * best;
				path.resize(i + 1);
				if (glm::length(glm::vec2(cut - path.back())) > 0.001f) {
					path.push_back(cut);
				}
				return true;
			}
		}
		return false;
	}
}
