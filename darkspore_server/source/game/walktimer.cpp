// Include
#include "walktimer.h"

#include <algorithm>
#include <cmath>
#include <utility>

// Game
namespace Game {
	namespace {
		float GroundLength(const glm::vec3& from, const glm::vec3& to) {
			return glm::length(glm::vec2(to.x - from.x, to.y - from.y));
		}
	}

	void WalkTimer::Start(const glm::vec3& from, const glm::vec3& to, float speed) {
		// A new walk while one is under way starts where the walker is on the old one. For an
		// untracked walk (a player's hero) the server stands somewhere else, on the old goal.
		const glm::vec3 start = IsWalking() ? GetPosition() : from;
		Start(std::vector<glm::vec3> { start, to });
		if (speed <= 0) {
			mDistanceLeft = 0;
		}
	}

	void WalkTimer::Start(const glm::vec3& from, const glm::vec3& to) {
		Start(from, to, 1.f);
	}

	void WalkTimer::Start(std::vector<glm::vec3> path) {
		mPoints = std::move(path);
		mAlong.assign(mPoints.size(), 0.f);
		for (size_t index = 1; index < mPoints.size(); ++index) {
			mAlong[index] = mAlong[index - 1] + GroundLength(mPoints[index - 1], mPoints[index]);
		}
		mLength = mAlong.empty() ? 0.f : mAlong.back();
		if (!mPoints.empty()) {
			mTo = mPoints.back();
		}
		mDistanceLeft = mLength;
	}

	void WalkTimer::Advance(float seconds, float speed) {
		// A slow below -100% gives a negative speed, which would walk the timer backwards.
		mDistanceLeft = std::max(0.f, mDistanceLeft - std::max(speed, 0.f) * std::max(seconds, 0.f));
	}

	void WalkTimer::Clear() {
		mDistanceLeft = 0;
	}

	float WalkTimer::GetDistanceLeft() const {
		return mDistanceLeft;
	}

	bool WalkTimer::IsWalking() const {
		return mDistanceLeft > 0;
	}

	size_t WalkTimer::SegmentAt(float travelled) const {
		// The last point at or behind the walker, so on a corner the segment is the one after it; a
		// segment of no length is passed over the same way.
		const auto after = std::upper_bound(mAlong.begin(), mAlong.end(), travelled);
		const size_t index = after == mAlong.begin() ? 0 : static_cast<size_t>(after - mAlong.begin()) - 1;
		return std::min(index, mPoints.size() - 2);
	}

	glm::vec3 WalkTimer::GetPosition() const {
		if (mPoints.size() < 2 || mLength <= 0 || mDistanceLeft <= 0) {
			return mTo;
		}
		const float travelled = mLength - mDistanceLeft;
		const size_t index = SegmentAt(travelled);
		const float segment = mAlong[index + 1] - mAlong[index];
		if (segment <= 0) {
			return mPoints[index + 1];
		}
		return glm::mix(mPoints[index], mPoints[index + 1], (travelled - mAlong[index]) / segment);
	}

	glm::vec3 WalkTimer::GetPointAhead(float distance) const {
		if (mPoints.size() < 2 || mLength <= 0 || mDistanceLeft <= 0) {
			return mTo;
		}

		// As 0x9e9770 does: the walker's position, the next corner (0x9fa610 asks the mover for two)
		// and the one after, or the end when there are fewer. The first of the two legs that is longer
		// than the distance holds the point, that far from the leg's own start; when neither is, the
		// point is the second corner. So past a corner it is up to the distance beyond it, and it never
		// cuts the corner. The client measures in 3D; here across the ground, as the walk is. With two
		// corners the client reads the first from the mover (+0x2cc, 0x9f9720), taken to be the next
		// corner (INFERRED: the decompile does not name the field).
		const size_t index = SegmentAt(mLength - mDistanceLeft);
		const glm::vec3 legs[3] = {
			GetPosition(),
			mPoints[index + 1],
			index + 2 < mPoints.size() ? mPoints[index + 2] : mPoints[index + 1],
		};
		const float ahead = std::max(distance, 0.f);
		for (size_t leg = 0; leg < 2; ++leg) {
			const float length = GroundLength(legs[leg], legs[leg + 1]);
			if (ahead < length) {
				return glm::mix(legs[leg], legs[leg + 1], ahead / length);
			}
		}
		return legs[2];
	}

	glm::vec3 WalkTimer::GetHeading() const {
		if (!IsWalking() || mPoints.size() < 2) {
			return glm::vec3(0.f);
		}
		const size_t index = SegmentAt(mLength - mDistanceLeft);
		glm::vec2 heading(mPoints[index + 1] - GetPosition());
		if (glm::length(heading) <= 0.0001f) {
			heading = glm::vec2(mPoints[index + 1] - mPoints[index]);
		}
		const float length = glm::length(heading);
		return length > 0.0001f ? glm::vec3(heading / length, 0.f) : glm::vec3(0.f);
	}

	const glm::vec3& WalkTimer::GetEnd() const {
		return mTo;
	}

	const std::vector<glm::vec3>& WalkTimer::GetPath() const {
		return mPoints;
	}

	glm::vec3 StopShort(const glm::vec3& from, const glm::vec3& goal, float stop) {
		const auto delta = goal - from;
		const float length = glm::length(delta);
		if (stop <= 0 || length <= 0) {
			return goal;
		}
		return length <= stop ? from : goal - delta * (stop / length);
	}

	void StopShortOnPath(std::vector<glm::vec3>& path, const glm::vec3& goal, float stop) {
		if (path.empty() || stop <= 0) {
			return;
		}

		const float stopSquared = stop * stop;
		for (size_t index = 0; index < path.size(); ++index) {
			const glm::vec3 start = path[index];
			const glm::vec3 offset = start - goal;
			const float startSquared = glm::dot(offset, offset);
			if (startSquared <= stopSquared) {
				path.resize(index + 1);
				return;
			}
			if (index + 1 == path.size()) {
				return;
			}

			// The first t in [0, 1] with |start + t * leg - goal| = stop: the smaller root, as the leg
			// starts outside the distance.
			const glm::vec3 leg = path[index + 1] - start;
			const float a = glm::dot(leg, leg);
			if (a <= 0) {
				continue;
			}
			const float b = 2.f * glm::dot(offset, leg);
			const float c = startSquared - stopSquared;
			const float discriminant = b * b - 4.f * a * c;
			if (discriminant < 0) {
				continue;
			}
			const float t = (-b - std::sqrt(discriminant)) / (2.f * a);
			if (t >= 0.f && t <= 1.f) {
				path[index + 1] = start + leg * t;
				path.resize(index + 2);
				return;
			}
		}
	}

	float LookaheadDistance(float speed) {
		return lookaheadSeconds * std::max(speed, 0.f);
	}
}
