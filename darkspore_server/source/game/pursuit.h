#ifndef _GAME_PURSUIT_HEADER
#define _GAME_PURSUIT_HEADER

// Include
#include <glm/glm.hpp>

#include <cstdint>
#include <optional>

// Game
namespace Game {
	// Pursuit
	// Where an agent walks to come within reach of a target, and when it is worth saying so again.
	// The client's MoveToRange (nThread.MoveTowardObject 0xa08fd0 -> 0xa149c0) walks at the target
	// itself and stops both footprints plus the range from it (the shipped Behavior_MoveToRange's
	// GetAdjustedRange returns the range unchanged; GetAdjustedRange2, with range - 1 past 10 and
	// 0.8 * range otherwise, is never called), on the line it comes in on, keeping after the target as
	// it moves. A mob does that (no spread). A hero's pet takes a slot around the target instead,
	// turned by a spread from the side it came in on, so two pets coming from one side do not stand
	// inside each other. The slot's bearing is chosen once for the target and kept: turned again on
	// every resend, the goal spun around the target (docs/sync.md cause 1).
	class Pursuit {
		public:
			// Only resent when the target moved this far (ground) since the goal was sent...
			static constexpr float resendDistance = 0.75f;
			// ... and no sooner than this after it. Both from Darkspin's NPC pursuit
			// (gameplay/npc_pursuit.go); the retail rate is not in the client.
			static constexpr uint64_t resendMilliseconds = 250;
			// The walk ends this much inside the reach: right on its edge, rounding left the agent out
			// of reach about half the time, and nothing sent it closer.
			static constexpr float insideReach = 0.01f;
			// An agent that stopped further than this from its goal (ground) did not get there.
			static constexpr float arrivedDistance = 0.1f;

			// The goal to walk to now, or nothing when the one sent still holds. distance is the reach,
			// centre to centre: 0xa15170 tests the centres' distance in 3D against both footprints plus
			// the range, so the goal is that far from the target counting the height between them, a
			// little inside (insideReach). spread turns the slot (radians, 0 for a mob); walking tells
			// whether the agent's walk there is still under way. While it walks, the goal is sent again
			// when the target moved resendDistance or the distance changed. Once it stands, also when the
			// target moved at all or the agent is not at the goal: arrived while its target moved a
			// little, or its walk ended short (a knockback, a slide, a push, a stop, a teleport, a walk the
			// mesh ended early). A goal that the last walk got nowhere toward (the mesh cannot take it
			// closer) is asked once more, then not again until it moves resendDistance, so an unreachable
			// goal is no stream of walk commands.
			std::optional<glm::vec3> Next(uint32_t targetId, const glm::vec3& agent, const glm::vec3& target,
				float distance, float spread, bool walking, uint64_t nowMs);

			// The pursuit is over (in reach, cast, or another target): the next one chooses afresh.
			void Reset();

			uint32_t GetTargetId() const;
			// From the target toward the slot, across the ground.
			const glm::vec3& GetBearing() const;

		private:
			uint32_t mTargetId = 0;
			glm::vec3 mBearing {};
			// What the last goal was sent for: the target's position, the goal, where the agent stood
			// and the distance.
			glm::vec3 mSentTarget {};
			glm::vec3 mSentGoal {};
			glm::vec3 mSentFrom {};
			float mSentDistance = 0;
			uint64_t mSentMs = 0;
			// The goal was sent again once already from where the agent stands.
			bool mRetried = false;
	};
}

#endif
