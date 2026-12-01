
#ifndef _GAME_LINEPOINT_HEADER
#define _GAME_LINEPOINT_HEADER

// Include
#include <glm/glm.hpp>

// Game
namespace Game {
	// LinePoint
	// The point of a segment nearest to a point, as the client's nMathUtil.ClosestPointOnLine (Darkspore.exe
	// 0xa0c570, its helper 0x7b0ed0) and nMathUtil.DistanceToLine (0xa0c490, helper 0x7b2010) find it. Both
	// take nine numbers: the point, the segment's start, the segment's end. "Line" is a segment: with
	// d = (point - start) . (end - start), the nearest point is the start when d <= 0, the end when
	// d >= |end - start|^2, else start + (end - start) * d / |end - start|^2. A segment of no length gives its
	// start (d is 0), so nothing divides by zero. The distance is the 3D distance from the point to that point.
	// The Shadow boss's minions (ability_position_shadow_boss_minion) and the BetweenOwnerAndTarget condition
	// ask them where a minion stands against the line from its owner to the owner's target.
	namespace LinePoint {
		inline glm::vec3 Closest(const glm::vec3& point, const glm::vec3& start, const glm::vec3& end) {
			const glm::vec3 along = end - start;
			const float d = glm::dot(point - start, along);
			if (d <= 0.f) {
				return start;
			}
			const float lengthSquared = glm::dot(along, along);
			if (d >= lengthSquared) {
				return end;
			}
			return start + along * (d / lengthSquared);
		}

		inline float Distance(const glm::vec3& point, const glm::vec3& start, const glm::vec3& end) {
			return glm::length(point - Closest(point, start, end));
		}
	}
}

#endif
