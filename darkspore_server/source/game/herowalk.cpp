// Include
#include "herowalk.h"

// Game
namespace Game {
	void HeroWalkState::StartPoint(const glm::vec3& goal, uint64_t nowMs, bool windowed, float stop) {
		mKind = Kind::Point;
		mGoal = goal;
		mTargetId = 0;
		mStop = stop;
		mWindowed = windowed;
		mArrived = false;
		mPlanNow = true;
		mNextPlanMs = nowMs;
	}

	void HeroWalkState::StartFollow(uint32_t targetId, float stop, uint64_t nowMs) {
		mKind = Kind::Follow;
		mTargetId = targetId;
		mStop = stop;
		mWindowed = false;
		mArrived = false;
		mPlanNow = true;
		mNextPlanMs = nowMs;
	}

	void HeroWalkState::Rebase(float distanceFromWalkEnd) {
		if (mKind == Kind::None) {
			return;
		}
		if (mArrived) {
			if (distanceFromWalkEnd <= heroArrivedResume) {
				return;
			}
			mArrived = false;
		}
		mPlanNow = true;
	}

	void HeroWalkState::End() {
		*this = HeroWalkState {};
	}

	bool HeroWalkState::TakeReplan(uint64_t nowMs) {
		switch (mKind) {
			case Kind::None:
				return false;

			case Kind::Follow:
				mPlanNow = false;
				return true;

			case Kind::Point:
				if (mArrived) {
					return false;
				}
				if (!mPlanNow && nowMs < mNextPlanMs) {
					return false;
				}
				mPlanNow = false;
				mNextPlanMs = nowMs + heroReplanMs;
				return true;
		}
		return false;
	}

	void HeroWalkState::MarkArrived() {
		if (mKind == Kind::Point) {
			mArrived = true;
			mPlanNow = false;
		}
	}

	void HeroWalkState::ReplanNow() {
		if (mKind != Kind::None && !mArrived) {
			mPlanNow = true;
		}
	}

	HeroWalkState::Kind HeroWalkState::GetKind() const {
		return mKind;
	}

	bool HeroWalkState::IsActive() const {
		return mKind != Kind::None;
	}

	bool HeroWalkState::IsArrived() const {
		return mArrived;
	}

	bool HeroWalkState::IsWindowed() const {
		return mWindowed;
	}

	const glm::vec3& HeroWalkState::GetGoal() const {
		return mGoal;
	}

	uint32_t HeroWalkState::GetTargetId() const {
		return mTargetId;
	}

	float HeroWalkState::GetStop() const {
		return mStop;
	}

	glm::vec3 WindowGoal(const glm::vec3& from, const glm::vec3& goal, float window) {
		const glm::vec2 offset(goal.x - from.x, goal.y - from.y);
		const float length = glm::length(offset);
		if (length <= window || length <= 0.f) {
			return goal;
		}
		const float share = window / length;
		return from + (goal - from) * share;
	}

	HeroWalkPlan PlanHeroWalk(const NavMesh* mesh, float footprintRadius, const glm::vec3& from, const glm::vec3& goal, float stop,
		bool windowed, std::span<const GroundBox> doors) {
		HeroWalkPlan result;
		const auto target = windowed ? WindowGoal(from, goal) : goal;
		result.windowed = windowed && glm::length(glm::vec2(target - goal)) > 0.001f;
		// A windowed plan stops at the window's edge: the stop distance belongs to the real goal.
		result.plan = PlanWalk(mesh, footprintRadius, from, target, result.windowed ? 0.f : stop);
		result.cut = CutPathAtBoxes(result.plan.points, doors, footprintRadius);
		return result;
	}

	ClientRequestResult PredictClientRequest(const ClientRequestFacts& facts) {
		if (!facts.known || facts.silencedNonBasic || !facts.castReady) {
			return ClientRequestResult::Refused;
		}
		if (!facts.inRange) {
			return facts.shouldPursue ? ClientRequestResult::Pursue : ClientRequestResult::OutOfRange;
		}
		return ClientRequestResult::InRange;
	}

	const char* ClientRequestResultName(ClientRequestResult result) {
		switch (result) {
			case ClientRequestResult::Refused: return "refused";
			case ClientRequestResult::OutOfRange: return "outofrange";
			case ClientRequestResult::Pursue: return "pursue";
			case ClientRequestResult::InRange: return "inrange";
		}
		return "?";
	}

	float ClientRankedRange(float atRank, float atRankOne, int32_t rank, bool melee) {
		float range = atRank;
		if (range == 0.f && rank > 1) {
			range = atRankOne;
		}
		if (range <= 0.f && melee) {
			range = 2.f;
		}
		return range;
	}

	float ClientPursuitRange(const ClientRangeFacts& facts) {
		return ClientRankedRange(facts.range, facts.range, 1, facts.melee);
	}

	float ClientRange(const ClientRangeFacts& facts) {
		float range = ClientPursuitRange(facts);
		if (facts.basic && !facts.melee) {
			range *= 1.f + facts.rangeIncrease;
		}
		if (facts.aoe) {
			range *= 1.f + facts.aoeRadius;
		}
		return range;
	}

	bool ClientInRange(const ClientRangeFacts& facts, const glm::vec3& from) {
		const float range = ClientRange(facts);
		if (range <= 0.f) {
			return true;
		}
		if (facts.hasTarget && glm::distance(from, facts.target) - facts.heroFootprint - facts.targetFootprint <= range) {
			return true;
		}
		return glm::distance(from, facts.point) - facts.heroFootprint <= range;
	}

	RequestEffect DecideRequestEffect(ClientRequestResult result, int allowsMovement, bool facesPoint, bool pursuitAvailable) {
		switch (result) {
			case ClientRequestResult::Refused:
			case ClientRequestResult::OutOfRange:
				return RequestEffect::Keep;

			case ClientRequestResult::InRange:
				return allowsMovement == 1 && !facesPoint ? RequestEffect::Keep : RequestEffect::End;

			case ClientRequestResult::Pursue:
				return pursuitAvailable ? RequestEffect::Follow : RequestEffect::End;
		}
		return RequestEffect::End;
	}

	const char* RequestEffectName(RequestEffect effect) {
		switch (effect) {
			case RequestEffect::Keep: return "keep";
			case RequestEffect::End: return "end";
			case RequestEffect::Follow: return "follow";
		}
		return "?";
	}

	bool ServerMoveFollows(uint32_t targetId, uint32_t goalFlags) {
		return targetId != 0 && !(goalFlags & 0x100);
	}

	bool ServerMoveWindowed(uint32_t targetId) {
		return targetId == 0;
	}

	ServerMoveStep ServerMoveTrack::Step(uint64_t nowMs, std::optional<glm::vec3> targetAt) {
		if (follow && !targetAt) {
			return ServerMoveStep::Stop;
		}
		if (nowMs < nextMs) {
			return ServerMoveStep::Keep;
		}
		nextMs = nowMs + heroReplanMs;
		if (follow) {
			return glm::length(glm::vec2(targetAt->x - goal.x, targetAt->y - goal.y)) >= serverMoveReplanDistance
				? ServerMoveStep::Replan : ServerMoveStep::Keep;
		}
		return windowed ? ServerMoveStep::Replan : ServerMoveStep::Keep;
	}

	const char* ServerMoveStepName(ServerMoveStep step) {
		switch (step) {
			case ServerMoveStep::Keep: return "keep";
			case ServerMoveStep::Replan: return "replan";
			case ServerMoveStep::Stop: return "stop";
		}
		return "?";
	}
}
