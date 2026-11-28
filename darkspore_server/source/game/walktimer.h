#ifndef _GAME_WALKTIMER_HEADER
#define _GAME_WALKTIMER_HEADER

// Include
#include <glm/glm.hpp>

#include <cstddef>
#include <vector>

// Game
namespace Game {
	// A walk across the ground along a path of corners, timed at the walker's move speed. The server
	// follows an NPC's walk with it (a tracked walk, see Locomotion::StartTrackedWalk), so it has the
	// NPC where the client walks it, and reads from it the partial goal it streams. A path is a
	// straight line (two points) when there is no navmesh, or the corners PlanWalk found on it.
	// GetPosition (where the walker is now) and GetPointAhead (the partial goal) read the path.
	class WalkTimer {
		public:
			// A straight walk. No speed means the walk cannot be timed, so it counts as there. Started
			// while a walk is under way, it starts from where the walker is on that one, not from `from`.
			void Start(const glm::vec3& from, const glm::vec3& to, float speed);
			// A walk that is timed whatever the speed now: one of something that can walk but is held
			// (rooted, slowed to nothing) waits as the client's does, rather than counting as there.
			void Start(const glm::vec3& from, const glm::vec3& to);
			// A walk along corners, timed whatever the speed: path[0] is where it starts, the last point
			// where it ends. An empty path is no walk.
			void Start(std::vector<glm::vec3> path);
			// Moves on by the time at the speed the walker has now: the client re-reads it every frame
			// (0x9e6640 from 0x9e49d0), so a slow or the step into combat changes a walk under way.
			void Advance(float seconds, float speed);
			void Clear();

			// Ground distance still to walk.
			float GetDistanceLeft() const;
			bool IsWalking() const;

			// Where the walker is now: on its path, as far along as it walked.
			glm::vec3 GetPosition() const;
			// The partial goal `distance` ahead (0x9e9770): along the next two corners, each measured from
			// its start; the last of them when both are shorter.
			glm::vec3 GetPointAhead(float distance) const;
			// The way the walker heads now, across the ground and of length 1: toward the next corner.
			// Zero once it is there.
			glm::vec3 GetHeading() const;
			// Where the walk ends.
			const glm::vec3& GetEnd() const;
			// The whole path, from where the walk started.
			const std::vector<glm::vec3>& GetPath() const;

		private:
			// The segment the walker is on: from mPoints[i] to mPoints[i + 1].
			size_t SegmentAt(float travelled) const;

			std::vector<glm::vec3> mPoints;
			// Ground length from the start to each point.
			std::vector<float> mAlong;
			glm::vec3 mTo {};
			float mLength = 0;
			float mDistanceLeft = 0;
	};

	// Where a walk from `from` to `goal` ends when it stops `stop` short of the goal (as the client
	// stops a walk at its stop distance). Within the distance already, it stays where it is.
	glm::vec3 StopShort(const glm::vec3& from, const glm::vec3& goal, float stop);

	// Cuts a path where it first comes within `stop` of `goal` (straight distance, as StopShort), so a
	// walk around a corner stops as soon as it is in reach. A path that never comes that close is kept
	// whole; one that starts within it is cut to its start. On two points this is StopShort.
	void StopShortOnPath(std::vector<glm::vec3>& path, const glm::vec3& goal, float stop);

	// How far ahead of its own walker the retail server put the partial goal it sent: 0.75 s at the
	// walker's speed (0x9e9770, called from 0x9ea9cb; the clients walk to it, 0x9ea1a0).
	constexpr float lookaheadSeconds = 0.75f;
	float LookaheadDistance(float speed);
}

#endif
