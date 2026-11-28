// Include
#include "levelexit.h"

#include "conditionregistry.h"
#include "instance.h"
#include "lua.h"
#include "noun.h"
#include "object.h"
#include "objectmanager.h"

#include "utils/functions.h"

#include <format>

// Game
namespace Game {
	LevelExit::LevelExit(Instance& game) : mGame(game) {}

	uint32_t LevelExit::NounId() {
		return utils::hash_id("LevelExitPoint.Noun");
	}

	void LevelExit::Create(const std::vector<MarkerPtr>& markers) {
		for (const auto& marker : markers) {
			if (!marker || marker->GetNoun() != NounId()) {
				continue;
			}

			const auto agent = mGame.GetObjectManager().Create(marker);
			if (!agent) {
				continue;
			}

			Add(agent);
		}
	}

	void LevelExit::Add(const ObjectPtr& agent) {
		if (!agent) {
			return;
		}

		// Its noun has no network component (hasNetworkComponent false), so the client has no use
		// for it; only the circle its BeamOut puts down is sent.
		agent->MarkServerOnly();
		mAgents.push_back(agent);
		mCast.push_back(false);

		const auto& at = agent->GetPosition();
		mGame.GetLua().Trace(std::format("EXIT object={} at={:.1f},{:.1f},{:.1f}", agent->GetId(), at.x, at.y, at.z));
	}

	bool LevelExit::HasCast() const {
		for (const bool cast : mCast) {
			if (cast) {
				return true;
			}
		}
		return false;
	}

	void LevelExit::Update(uint64_t nowMs) {
		if (nowMs < mNextCheckMs) {
			return;
		}
		mNextCheckMs = nowMs + checkMilliseconds;

		for (size_t i = 0; i < mAgents.size(); ++i) {
			const auto& agent = mAgents[i];
			if (mCast[i] || !agent || agent->IsMarkedForDeletion()) {
				continue;
			}

			// With AI_MOBS on, the brain may run the same gambit first; then the cast is already going.
			if (mGame.GetLua().GetRunningCasts().Any(agent->GetId())) {
				mCast[i] = true;
				continue;
			}
			mCast[i] = RunGambits(agent);
		}
	}

	bool LevelExit::RunGambits(const ObjectPtr& agent) {
		const auto& noun = agent->GetNoun();
		const auto& definition = noun ? noun->GetAIDefinition() : nullptr;
		if (!definition) {
			return false;
		}

		auto& lua = mGame.GetLua();
		for (const auto& node : definition->GetNodes()) {
			const auto& phase = node.GetPhaseData();
			if (!phase) {
				continue;
			}

			// A prioritized list: the first gambit whose condition holds goes.
			for (const auto& gambit : phase->GetGambit()) {
				const auto result = lua.GetConditions().Evaluate(gambit.GetCondition(), gambit.GetConditionProperties(), agent->GetId());
				if (!result.passed) {
					continue;
				}

				if (!lua.GetAbility(gambit.GetAbility())) {
					lua.Trace(std::format("EXIT object={} has no ability {:#010x}", agent->GetId(), gambit.GetAbility()));
					return false;
				}

				RakNet::CombatData cast {};
				cast.abilityId = gambit.GetAbility();
				cast.abilityRank = 1;
				cast.targetId = result.targetId;
				cast.cursorPosition = result.position.value_or(agent->GetPosition());
				cast.targetPosition = cast.cursorPosition;
				lua.Trace(std::format("EXIT object={} condition={} ability={:#010x}", agent->GetId(), gambit.GetConditionName(), cast.abilityId));
				return mGame.UseAbility(agent, cast);
			}
		}
		return false;
	}
}
