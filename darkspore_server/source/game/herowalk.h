#ifndef _GAME_HEROWALK_HEADER
#define _GAME_HEROWALK_HEADER

// Include
#include "navigation.h"
#include "pathcut.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <span>

// Game
namespace Game {
	// What a player's client walks its own hero toward between two of its commands, so the server can
	// walk the hero there too (docs/sync.md, hero walks). The client is authoritative for its own hero:
	// each command's stamp places the hero again (Rebase), and the server only fills the time between.
	//
	// The client walks its own hero with the same mover the native server runs for every creature
	// (0x4e64d0 -> 0x9bf1b0 -> 0x9ea1a0): a type 3 is applied through 0x4e5b90 case 3 -> 0xa147d0 (a
	// point goal, stop distance 0). The mover plans again every rand * 0.1 + 0.2 s, at once on the first
	// frame, until it arrives (+0x1a8), each time toward the goal clamped to 15 m from the hero
	// (0x9e82c0, 0x9e7e70) when it is a player avatar's point goal with no target (0x9e8700).
	class HeroWalkState {
		public:
			enum class Kind : uint8_t {
				None,
				// A point goal: a type 3 move.
				Point,
				// After an object, re-planned every tick (S4: pursuits).
				Follow,
			};

			// A player's point walk. windowed: the goal is clamped to heroGoalWindow at each plan (0x9e8700:
			// a player avatar's goal with no target object, a move and a pursuit of a ground point alike).
			// stop: how far short of the goal it ends (a pursuit of a point, 0xa148c0: footprint + range).
			void StartPoint(const glm::vec3& goal, uint64_t nowMs, bool windowed = true, float stop = 0.f);
			void StartFollow(uint32_t targetId, float stop, uint64_t nowMs);
			// A new stamp placed the hero. On a walk under way the next plan is due at once. On one that
			// arrived, the hero is only placed, unless the stamp is more than heroArrivedResume from where
			// the server's walk ended: then the client is still on its last plan, and the walk resumes
			// toward the same goal. INFERRED: the 0.5 m (an arrived client mover does not plan again, +0x1a8).
			void Rebase(float distanceFromWalkEnd);
			void End();

			// Whether a plan is due now, and starts the next wait: a point walk at once, then every
			// heroReplanMs until it arrived; a follow on every call (every tick).
			bool TakeReplan(uint64_t nowMs);
			// The walk reached a goal inside its window: no more plans.
			void MarkArrived();
			// Something other than the walk moved the hero while it walks (a jump the server gave it just
			// landed): the next plan is due at once. A no-op on an arrived walk or without one.
			void ReplanNow();

			Kind GetKind() const;
			bool IsActive() const;
			bool IsArrived() const;
			bool IsWindowed() const;
			const glm::vec3& GetGoal() const;
			uint32_t GetTargetId() const;
			float GetStop() const;

		private:
			Kind mKind = Kind::None;
			glm::vec3 mGoal {};
			uint32_t mTargetId = 0;
			float mStop = 0;
			uint64_t mNextPlanMs = 0;
			bool mWindowed = true;
			bool mArrived = false;
			bool mPlanNow = false;
	};

	// The client's goal window for a player avatar's point goal (0x9e7e70: 15 m).
	constexpr float heroGoalWindow = 15.f;
	// INFERRED: the client re-plans every 0.2 + rand * 0.1 s (0x9ea1a0, +0x1a4); the server takes the mean,
	// with no random draw, so the self-check's draw order stays as it was.
	constexpr uint64_t heroReplanMs = 250;
	// INFERRED (see HeroWalkState::Rebase).
	constexpr float heroArrivedResume = 0.5f;
	// INFERRED: within this across the ground a hero stands at its plan's end (an arrived walk; a windowed
	// plan that got no further). Not from the client, a float tolerance.
	constexpr float heroArrivedTolerance = 0.05f;
	// INFERRED: a stale move's stamp within this of the server's position was built after the teleport
	// that raised the stamp (the hero walks from where the teleport put it); further, before it, and the
	// teleport stopped the hero on its client (0x5392f0 -> 0x4dfad0(1)): no walk.
	constexpr float heroStaleWalkReach = 3.f;

	// The goal clamped to `window` from `from` along the straight line, across the ground; the goal itself
	// when it is closer. 0x9e7e70 measures and clamps in 3D: across the ground is a deliberate deviation
	// (INFERRED harmless, 7 cm of 15 m at a 10 % slope).
	glm::vec3 WindowGoal(const glm::vec3& from, const glm::vec3& goal, float window = heroGoalWindow);

	struct HeroWalkPlan {
		WalkPlan plan;
		// The goal was further than the window, so the walk's end is not the goal.
		bool windowed = false;
		// A closed door cut the walk short (CutPathAtBoxes).
		bool cut = false;
	};
	// A hero's walk on the level's mesh: PlanWalk on the layer for its footprint (LayerForRadius, as
	// 0x9e6160), toward the goal clamped to the window when `windowed`. Heights keep the hero's own
	// height against the mesh (PlanWalk): the mesh lies about 0.4 m above the ground the stamps report.
	// INFERRED: a goal off the hero's island ends at the island's closest spot (PlanWalk), a stand-in for
	// the client's 1 m step-back (0x9e7f50).
	// Closed horde doors (`doors`) cut the walk where the hero's footprint meets them (INFERRED, the client's
	// physics stops it there).
	HeroWalkPlan PlanHeroWalk(const NavMesh* mesh, float footprintRadius, const glm::vec3& from, const glm::vec3& goal, float stop,
		bool windowed, std::span<const GroundBox> doors = {});

	// What the client's check of a request returns (0x4e54d0), as far as the server can tell it, in its order:
	// - Refused: no definition, a rank outside 1-8, Silence on a non-basic ability (-0x2709: attribute 14
	//   above 0 and the IsBasic bit clear, 0x9ddd10), a cooldown (-9999, 0x4d67e0), not enough mana
	//   (-0x270d), and the checks the server cannot see (-0x2706, -0x2704). No test of the target's health:
	//   the -0x2705 refusal of a basic at a gone or dead target is the native cast check's (0x9e0660) only.
	//   Result 4 (in range but IsAbleToHit false, 0x9dd800) cannot happen for a hero: 0x9dd800 returns 1 at
	//   once for a player avatar caster (object +0x5c), so InRange is exact.
	// - OutOfRange: the range check fails (0x9de710) for an ability without shouldPursue (+0x151): -9996.
	// - Pursue: the same for one with shouldPursue: 3.
	// - InRange: 1.
	enum class ClientRequestResult : uint8_t { Refused, OutOfRange, Pursue, InRange };
	struct ClientRequestFacts {
		bool known = false;
		// Cooldown and mana (Instance::IsCastReady).
		bool castReady = true;
		bool silencedNonBasic = false;
		bool inRange = true;
		bool shouldPursue = false;
	};
	ClientRequestResult PredictClientRequest(const ClientRequestFacts& facts);
	const char* ClientRequestResultName(ClientRequestResult result);

	// The client's ranged range (0x9dddc0, and the same read at the top of 0x9de710): the range at the rank;
	// 0 at a rank above 1 falls back to rank 1's; none (at or below 0) on a melee ability (descriptor bit 0)
	// is 2.0, the float at 0x1164b20 in the client's static data. No RangeIncrease or AoeRadius here.
	float ClientRankedRange(float atRank, float atRankOne, int32_t rank, bool melee);

	// The client's range check (0x9de710) from the hero at `from`: the ranked range (`range`, after the rank
	// fallback of ClientRankedRange; the melee 2.0 is applied here), times 1 + RangeIncrease for a basic that
	// is not melee and 1 + AoeRadius for an AoE. No range: in range. With a target object, in range when the
	// 3D distance less both footprints is within it; else (no target, or a target out of range) when the
	// distance to the target point less the hero's footprint is. The authority slack is 0 (0xdf3160 returns
	// 0 in this build).
	struct ClientRangeFacts {
		float range = 0;
		bool melee = false;
		bool basic = false;
		bool aoe = false;
		float rangeIncrease = 0;
		float aoeRadius = 0;
		float heroFootprint = 0;
		// A target object: its centre and footprint.
		bool hasTarget = false;
		glm::vec3 target {};
		float targetFootprint = 0;
		glm::vec3 point {};
	};
	bool ClientInRange(const ClientRangeFacts& facts, const glm::vec3& from);
	// The range the in-range test uses (0x9de710's, before slack): with RangeIncrease and AoeRadius.
	float ClientRange(const ClientRangeFacts& facts);
	// The range the client pursues with: 0x4d5a90 keeps 0x9dddc0(rank) in the slot (+0x50) and stops a
	// result 3's pursuit at 0.9 x it (0xa149c0) or at it (0xa148c0), and 0x4d64d0's reply 8 re-aims at it
	// when a result 1 waits in the in-range slot.
	// The bare ranked range, the melee 2.0 included, without RangeIncrease or AoeRadius.
	float ClientPursuitRange(const ClientRangeFacts& facts);

	// What a request (types 7, 8, 9, 11) does to the hero's walk on its client, decided when the client
	// predicts it (0x4d5a90), not by the server's reply. 0x4d5a90 touches the mover only on results 1 and 3:
	// - Refused or OutOfRange: nothing; the walk goes on (Keep);
	// - InRange (1): when faceTargetOnCreate (+0x15c) is set and the target point is not exactly zero, the
	//   client turns its hero to the point (0xa15610: flags 0x42, the goal at its own position), which stops
	//   it (End). Otherwise it stops (0xa14d70) unless allowsMovement (+0x5c) is 1 (nAllowsMovement Always,
	//   0x9dd580): then the walk goes on (Keep);
	// - Pursue (3): the move goal is replaced by a pursuit of the target (0xa149c0 at 0.9 x range, 0xa148c0
	//   for a point) (Follow). Without HERO_PURSUIT_WALK (pursuitAvailable false), the walk ends at the
	//   request's stamp: the frozen stamp the server always had.
	enum class RequestEffect : uint8_t { Keep, End, Follow };
	RequestEffect DecideRequestEffect(ClientRequestResult result, int allowsMovement, bool facesPoint, bool pursuitAvailable);
	const char* RequestEffectName(RequestEffect effect);

	// A walk the server gives a player's hero (a charge's MoveToObject, a fear's MoveToPointExact), as its
	// client's mover walks it after the locomotion update (0x539900 -> 0x9ea1a0), behind HERO_MOVE_REPLAN:
	// - after a target object (a target id without 0x100): planned again toward where the target is now
	//   (the client plans to it every frame; the server every heroReplanMs once the target moved
	//   serverMoveReplanDistance from the walk's goal, as an NPC's walk after an object: INFERRED), never
	//   windowed (0x9e8700 windows only a goal with no target); a target that is gone stops it where it is;
	// - toward a point with no target: clamped to heroGoalWindow at each plan (0x9e8700 -> 0x9e82c0) and
	//   planned again every heroReplanMs while the last plan was clamped (INFERRED: the mean of 0.2-0.3 s);
	// - toward a point with a target it only faces (0x100): planned once; a plan again would find the same.
	bool ServerMoveFollows(uint32_t targetId, uint32_t goalFlags);
	bool ServerMoveWindowed(uint32_t targetId);
	// INFERRED, as Instance::UpdateWalkers' for an NPC.
	constexpr float serverMoveReplanDistance = 0.5f;
	enum class ServerMoveStep : uint8_t { Keep, Replan, Stop };
	struct ServerMoveTrack {
		glm::vec3 goal {};
		float stop = 0;
		uint32_t targetId = 0;
		bool follow = false;
		// The last plan was clamped to the window: the walk is not over at its end.
		bool windowed = false;
		uint64_t nextMs = 0;
		// What the locomotion's walk was started toward (Locomotion::IsWalkingTo): another walk in its place
		// is not this one.
		glm::vec3 walkGoal {};
		float walkStop = 0;
		// A jump the server gave the hero (a knockback) ended the walk in flight; the client's command stays
		// (ObjectJump 0x5390f0 leaves it), so the walk goes on from the landing.
		bool flew = false;
		// The locomotion's jump count when the walk was tracked or last looked at: a jump shorter than a tick
		// (started and landed between two looks) still ends the walk, and is seen by the count.
		uint32_t jumps = 0;

		// What is due at nowMs. targetAt: where the followed target is, none when it is gone (checked on every
		// call). A plan again is due every heroReplanMs; when it is due the next wait starts, whatever it gives.
		ServerMoveStep Step(uint64_t nowMs, std::optional<glm::vec3> targetAt);
	};
	const char* ServerMoveStepName(ServerMoveStep step);
}

#endif
