// Include
#include "walksends.h"

#include <algorithm>
#include <cmath>

// Game
namespace Game {
	namespace {
		// Within this the partial goal counts as the same point.
		constexpr float samePoint = 0.01f;
		// Within this two stop distances are the same.
		constexpr float sameStop = 0.001f;

		bool SameKind(const MoveCommand& a, const MoveCommand& b) {
			return a.flags == b.flags && a.targetId == b.targetId && std::abs(a.stopDistance - b.stopDistance) < sameStop;
		}

		// The angle between two facings across the ground; no facing at all counts as the same.
		float TurnBetween(const glm::vec3& a, const glm::vec3& b) {
			const glm::vec2 from(a.x, a.y);
			const glm::vec2 to(b.x, b.y);
			const float lengths = glm::length(from) * glm::length(to);
			if (lengths <= 0.000001f) {
				return glm::length(from) == glm::length(to) ? 0.f : 3.14159265f;
			}
			return std::acos(std::clamp(glm::dot(from, to) / lengths, -1.f, 1.f));
		}
	}

	bool IsWalkFlags(uint32_t flags) {
		return (flags & (0x001 | 0x400)) != 0 && (flags & (0x008 | 0x020)) == 0;
	}

	bool WalkSends::NeedsCommand(const MoveCommand& command, bool walkUnderWay) const {
		return !walkUnderWay || !mCommand || !SameKind(*mCommand, command);
	}

	WalkSends::Turn WalkSends::CheckTurn(const MoveCommand& command, bool asked, uint64_t nowMs) const {
		if (!mCommand || !SameKind(*mCommand, command)) {
			return Turn::Send;
		}

		const float turned = TurnBetween(mCommand->facing, command.facing);
		const float pointMoved = glm::distance(mCommand->targetPosition, command.targetPosition);
		if (turned < 0.01f && pointMoved < 0.05f) {
			return Turn::Repeat;
		}
		if (asked) {
			return Turn::Send;
		}
		if (turned < turnRadians) {
			return Turn::Repeat;
		}
		return nowMs < mCommandMs + partialMilliseconds ? Turn::Later : Turn::Send;
	}

	void WalkSends::CommandSent(const MoveCommand& command, uint64_t nowMs) {
		mCommand = command;
		mCommandMs = nowMs;
	}

	bool WalkSends::ShouldSendPartial(const glm::vec3& point, const glm::vec3& walker, bool end, uint64_t nowMs) const {
		if (!mPartial) {
			return true;
		}
		const float moved = glm::distance(*mPartial, point);
		if (moved < samePoint || nowMs < mPartialMs + partialMilliseconds) {
			return false;
		}
		// Closing on it: nearer the last point than half the lookahead. Only a walker slower than about
		// 2 units a second gets there before the point has moved partialStep.
		const bool closing = glm::distance(walker, *mPartial) < 0.5f * glm::distance(walker, point);
		return end || moved >= partialStep || closing;
	}

	bool WalkSends::PartialDiffers(const glm::vec3& point) const {
		return !mPartial || glm::distance(*mPartial, point) >= samePoint;
	}

	void WalkSends::PartialSent(const glm::vec3& point, uint64_t nowMs) {
		mPartial = point;
		mPartialMs = nowMs;
	}

	bool WalkSends::IsWalkCommand() const {
		return mCommand && IsWalkFlags(mCommand->flags);
	}

	const std::optional<MoveCommand>& WalkSends::GetLastCommand() const {
		return mCommand;
	}

	const std::optional<glm::vec3>& WalkSends::GetLastPartial() const {
		return mPartial;
	}
}
