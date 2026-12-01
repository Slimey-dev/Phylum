
#ifndef _GAME_LOCOMOTION_HEADER
#define _GAME_LOCOMOTION_HEADER

// Include
#include "predefined.h"
#include "homingflight.h"
#include "herowalk.h"
#include "jumparc.h"
#include "lobarc.h"
#include "projectilepasslist.h"
#include "projectilesweep.h"
#include "walksends.h"
#include "walktimer.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <deque>
#include <optional>
#include <unordered_set>
#include <vector>
#include <bitset>
#include <memory>

// RakNet
namespace RakNet {
	class BitStream;
}

// Game
namespace Game {
	/*
		Goal flags
			0x001 = move?
			0x002 = used with 0x100 in "TurnToFaceTargetObject" (stand still?)
			0x004 = used with some jump functions and slide
			0x008 = apply external velocity?
			0x020 = stop?
			0x040 = has target object (ignored if flag 0x001 is set)
			0x100 = face object when moving?
			0x400 = something
			0x800 = start rotating towards facing direction?
	*/

	// LocomotionDataBits
	namespace LocomotionDataBits {
		enum : uint8_t {
			LobStartTime = 0,
			LobPreviousSpeedModifier,
			LobParameters,
			ProjectileParameters,
			GoalFlags,
			GoalPosition,
			PartialGoalPosition,
			Facing,
			ExternalLinearVelocity,
			ExternalForce,
			AllowedStopDistance,
			DesiredStopDistance,
			TargetId,
			TargetPosition,
			ExpectedGeoCollision,
			InitialDirection,
			Offset,
			ReflectedLastUpdate,
			Count
		};
	}

	// LocomotionEvent
	enum class LocomotionEvent : uint8_t {
		None = 0,
		NearGoal,

	};

	// Who a tracked walk belongs to. A server walk is one the server gives (an NPC's every walk, a hero's
	// charge or fear): the server is authoritative for it. A player walk is a player's hero walking where
	// its client walks it (HeroWalker, HERO_WALK): only simulated, re-anchored on every command's stamp.
	enum class WalkOrigin : uint8_t {
		Server,
		Player,
	};

	// GoalFlags
	enum class GoalFlags : uint32_t {

	};

	// LobParameters
	class LobParameters {
		public:
			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

		public:
			glm::vec3 mStartPosition {};
			glm::vec3 mDestination {};
			glm::vec3 mUpDirection {};
			glm::vec3 mPlaneDirection {};

			int32_t mBounceNumber = 0;

			float mPlaneVelocity = 0;
			float mHeight = 0;
			float mDuration = 0;
			float mUpQuadratic = 0;
			float mUpLinear = 0;
			float mPlaneLinear = 0;
			float mBounceRestitution = 0;

			bool mGroundCollisionOnly = false;
			bool mStopBounceOnCreatures = false;

			friend class Locomotion;
	};

	// ProjectileParameters
	class ProjectileParameters {
		public:
			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

		public:
			glm::vec3 mDirection {};

			uint32_t mJinkInfo = 0;

			float mSpeed = 0;
			float mAcceleration = 0;
			float mRange = 0;
			float mSpinRate = 0;
			float mHomingDelay = 0;
			float mTurnRate = 0;
			float mTurnAcceleration = 0;
			float mEccentricity = 0;
			float mCombatantSweepHeight = 0;

			uint8_t mProjectileFlags = 0;

			bool mPiercing = false;
			bool mIgnoreGroundCollide = false;
			bool mIgnoreCreatureCollide = false;

			friend class Locomotion;
	};

	// Locomotion
	class Locomotion {
		public:
			Locomotion(const ObjectPtr& object);

			//
			const ObjectPtr& GetObject() const;

			// Simulate client positions
			void Update(float deltaTime);

			//
			ProjectileParameters& GetProjectileParameters();
			LobParameters& GetLobParameters();

			int32_t GetReflectedLastUpdate() const;
			void SetReflectedLastUpdate(int32_t lastUpdate);

			const glm::vec3& GetGoalPosition() const;
			const glm::vec3& GetPartialGoalPosition() const;
			const glm::vec3& GetFacing() const;
			const glm::vec3& GetExternalLinearVelocity() const;
			const glm::vec3& GetExternalForce() const;
			const glm::vec3& GetTargetPosition() const;
			const glm::vec3& GetExpectedGeoCollision() const;
			const glm::vec3& GetInitialDirection() const;
			const glm::vec3& GetOffset() const;

			void SetInitialDirection(const glm::vec3& direction);
			void SetTargetPosition(const glm::vec3& position);
			void SetExpectedGeoCollision(const glm::vec3& position);

			bool HasCollidedWithCreature() const;
			void SetHasCollidedWithCreature(bool hasCollided);

			// Marks where a shot's range is measured from.
			void BeginFlight(const glm::vec3& position);

			// Sends a lobbed projectile along an arc, from the given game time.
			void StartLob(const LobArc& arc, uint64_t startTime, bool groundCollisionOnly, bool stopBounceOnCreatures);
			bool HasLobFinished() const;

			// Gives the next creature this projectile hit, if one is waiting.
			bool TakeProjectileHit(SweepHit& hit);

			bool HasCollided() const;
			void SetHasCollided(bool hasCollided);

			uint32_t GetGoalFlags() const;
			uint32_t GetTargetId() const;
			void SetTargetId(uint32_t targetId);

			float GetAllowedStopDistance() const;
			float GetDesiredStopDistance() const;

			void SetGoalPosition(const glm::vec3& position);
			void SetGoalPositionWithDistance(const glm::vec3& position, float distance);
			void SetPartialGoalPosition(const glm::vec3& position);
			void SetGoalObject(const ObjectPtr& object, float distance, bool useTargetPosition, bool unk);
			void SetGoalObjectEx(const ObjectPtr& object, float distance, bool useTargetPosition);
			void SetGoalFlags(uint32_t flags);
			void SetFacing(const glm::vec3& facingPosition);
			void Stop();

			// FollowAsPet (client 0xa00550 -> 0xa14b40): follow an object and stop that far from it.
			// The client only marks its locomotion dirty; this answers whether the follow changed
			// enough to be sent again (another target or distance, or the target moved on).
			bool Follow(const ObjectPtr& object, float distance);

			// Stopped where it stands (Stop), with no walk, jump or push left.
			bool IsStopped() const;

			// Darkspore.exe 0xa099c0: moves at once to a position and faces a direction from there.
			// A direction with no length keeps the facing.
			void TeleportAndFace(const glm::vec3& position, const glm::vec3& direction);
			// A stop (0x020) that must move the client's object to the goal (ObjectTeleport), not yet
			// sent: TeleportAndFace, a jump cut short and the end of a push. Any other stop only stops
			// the client's walk where it has the object.
			bool IsTeleport() const;
			void ClearTeleport();
			// Unmarks the object's locomotion for the next update: what changed is not to be sent from there
			// (the player's own stop, which its client made itself; Server::HandleActionCommand).
			void Unmark();
			void TurnToFaceTargetObject(const ObjectPtr& object);
			void MoveToPointWhileFacingTarget(const glm::vec3& position, const ObjectPtr& object);
			void ApplyExternalVelocity(const glm::vec3& velocity);
			void ClearExternalVelocity();
			void ClearTargetObject();

			void FaceObjectDuringMove(const ObjectPtr& object);

			// Both start a JumpArc and give it, or nothing when the move cannot start.
			const JumpArc* SlideToPoint(const glm::vec3& position, float speed);
			const JumpArc* Jump(const glm::vec3& direction, float distance, float speed, const glm::vec3& facing,
				float minJumpHeight, float maxJumpHeight, float rangeToHitMaxJumpHeight, bool param_9);
			bool IsJumping() const;

			// Times a walk the server does not follow, from where the object stood: a player's hero,
			// whose client walks it and reports where it is.
			void StartWalk(const glm::vec3& from, const glm::vec3& to, float speed);
			// A walk the server follows: each update moves the object on along it by the real time since
			// the last, at the speed it has then, as the client walks it (0x9ea1a0; the speed is read every
			// frame, 0x9e6640). For an NPC's every walk and a hero's charge, whose hits and end depend on
			// where it is on the way. Something with no speed at all stays where it is. One started in the
			// air waits for the landing.
			void StartTrackedWalk(const glm::vec3& from, const glm::vec3& to);
			// The same along a path of corners (PlanWalk): path[0] where the walker is, the last point
			// where it stops. goal and stop are what it was planned toward, for IsWalkingTo.
			void StartTrackedWalk(std::vector<glm::vec3> path, const glm::vec3& goal, float stop, WalkOrigin origin = WalkOrigin::Server);
			// A tracked walk toward this goal and stop distance is under way, so planning it again would
			// find the same corners.
			bool IsWalkingTo(const glm::vec3& goal, float stop) const;
			const glm::vec3& GetWalkGoal() const;
			float GetWalkStop() const;
			const std::vector<glm::vec3>& GetWalkPath() const;
			// A walk after an object that moved: the goal follows the object, and the command stays as
			// sent (Instance::UpdateWalkers re-plans the walk).
			void KeepAfterTarget(const glm::vec3& position);
			// Whether a walk after a moving object is due to be planned again, and starts the next wait.
			bool TakeReplan(uint64_t nowMs);
			// Forgets the walk without moving the object: it stays where the walk had it, or was put
			// somewhere else (a teleport).
			void EndWalk();
			float GetWalkDistanceLeft() const;
			// A walk is under way.
			bool IsWalking() const;
			// A tracked walk is under way: one the server walks (an NPC's, a hero's charge), not a player's.
			bool IsWalkingTracked() const;
			// A tracked walk the server gives (IsWalkingTracked and not a player walk): an NPC's, a hero's charge.
			bool IsServerWalk() const;
			// A player's hero walking where its client walks it (HeroWalker).
			bool IsPlayerWalk() const;
			// The velocity of a tracked walk now: its heading across the ground times the speed it moves at
			// (0 while held); zero with no tracked walk or in a jump.
			glm::vec3 GetWalkVelocity() const;
			// Where a tracked walk has the object at this moment, without moving anything (the walk timer
			// read at the real time now): for judging a command's stamp between two updates. The position
			// itself when no tracked walk is under way or a jump flies.
			glm::vec3 PositionNow() const;
			// What the player's client walks its hero toward (HeroWalker). Cleared by Stop (and so by
			// TeleportAndFace) and by a server walk.
			HeroWalkState& GetHeroWalk();
			const HeroWalkState& GetHeroWalk() const;
			// Where the walk ends (or ended).
			const glm::vec3& GetWalkEnd() const;
			// The partial goal the retail server streamed for its walkers (0x9e9770): the point 0.75 s at
			// the walker's speed ahead of where it is now, along its walk, at most the walk's end.
			glm::vec3 GetPointAhead() const;
			// Moves a tracked walk on to now (the real time since it last moved), so a redirect, a turn or
			// a stop between two updates starts or ends it where the walker is now. Lua threads run
			// between the 50 ms updates, and each of their redirects lost up to 50 ms of walk.
			void CatchUpWalk();
			// The speed a walk moves on at now: the walker's, or none while it is held (Immobilized).
			float GetWalkSpeedNow() const;
			// Where a walk asked for now starts: where a jump in flight lands, else where the object is.
			glm::vec3 GetWalkStart() const;
			// Whether a jump or slide came down since the last call.
			bool TakeLanding();
			// How many jumps or slides this object started: one that flew and landed between two looks of a
			// watcher (shorter than a tick) still counts.
			uint32_t GetJumpCount() const;

			// What the clients were last told about this walker (NPCs only, see Instance::MoveObject).
			WalkSends& GetSends();
			// What an ObjectPlayerMove of this locomotion tells the clients, for the send policy.
			MoveCommand GetCommand() const;
			// Whether a POS line is due for this walker's trace (every 250 ms of a walk, and once when it
			// has ended), and marks it done.
			bool TakePositionTrace(uint64_t nowMs, bool walking);

			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;
			// Only the fields of a move (goal flags to target position), all of them. The client's
			// reflected receiver (0x539900) takes it for every object, the player's own hero too.
			void WriteMoveReflection(RakNet::BitStream& stream) const;

		private:
			bool CanHit(const ObjectPtr& collidingObject) const;
			// Whether a creature the shot reached lets it through (Incorporeal, Intangible).
			bool PassesThrough(uint32_t creatureId);
			glm::vec3 GetProjectileHalfExtent() const;

			// Goal and partial goal at the object's position, so a stop stays where it is.
			void HoldPosition();
			// Moves the walk on by the real time since it last moved (fallbackSeconds the first time).
			void AdvanceWalk(float fallbackSeconds);
			std::vector<SweepHit> SweepCreatures(const glm::vec3& from, const glm::vec3& to);
			void SteerToTarget(float deltaTime);
			void FlyLob(float deltaTime);

			void Projectile(float value);
			void OrbitOwner(float value);
			void GroundRoll(float value);
			bool JumpSimulation(float value);


		private:
			ObjectPtr mObject;

			ProjectileParameters mProjectileParameters;

			LobParameters mLobParameters;

			glm::vec3 mGoalPosition {};
			glm::vec3 mPartialGoalPosition {};
			glm::vec3 mFacing {};
			glm::vec3 mExternalLinearVelocity {};
			glm::vec3 mExternalForce {};
			glm::vec3 mTargetPosition {};
			glm::vec3 mExpectedGeoCollision {};
			glm::vec3 mInitialDirection {};
			glm::vec3 mOffset {};

			uint64_t mLobStartTime = 0;

			uint32_t mGoalFlags = 0;
			uint32_t mTargetId = 0;

			int32_t mReflectedCurrentUpdate = -1;
			int32_t mReflectedLastUpdate = 0;

			float mLobPrevSpeedModifier = 0;
			float mAllowedStopDistance = 0;
			float mDesiredStopDistance = 0;

			bool mHasCollidedWithCreature = false;
			bool mHasCollided = false;

			glm::vec3 mFlightStart {};
			// A homing shot's periods (homingflight.h).
			HomingState mHoming;

			std::optional<LobArc> mLobArc;
			float mLobSeconds = 0;
			std::optional<JumpArc> mJumpArc;
			float mJumpSeconds = 0;
			WalkTimer mWalk;
			WalkSends mSends;
			// The real time the walk last moved on (utils::get_milliseconds).
			uint64_t mWalkClockMs = 0;
			uint64_t mPositionTraceMs = 0;
			uint64_t mReplanMs = 0;
			// What the tracked walk was planned toward.
			glm::vec3 mWalkGoal {};
			float mWalkStop = 0;
			bool mPositionTraceEnded = true;
			bool mWalkTracked = false;
			WalkOrigin mWalkOrigin = WalkOrigin::Server;
			HeroWalkState mHeroWalk;
			bool mTeleport = false;
			bool mLanded = false;
			uint32_t mJumpCount = 0;

			std::deque<SweepHit> mPendingHits;
			std::unordered_set<uint32_t> mHitIds;
			ProjectilePassList mPassedThrough;

			std::bitset<LocomotionDataBits::Count> mDataBits;
	};
}

#endif
