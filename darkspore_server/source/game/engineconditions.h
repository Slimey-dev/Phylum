#ifndef _GAME_ENGINECONDITIONS_HEADER
#define _GAME_ENGINECONDITIONS_HEADER

// Include
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>

// Game
namespace Game {
	// EngineConditions
	// AI conditions the engine answers instead of the shipped script, for scripts that are stand-ins
	// in the client's files. Condition_BossDead.lua always gives false (nCondition_BossDead[1] returns
	// false), so with it LevelExitPoint's gambit never opens the exit; the original server's must have
	// read the director's boss flag (INFERRED: nGameDirector.IsBossDead, 0xa05850).
	class EngineConditions {
		public:
			using Condition = std::function<bool(uint32_t agentId)>;

			void Set(uint32_t conditionId, Condition condition) {
				mConditions[conditionId] = std::move(condition);
			}

			bool Contains(uint32_t conditionId) const {
				return mConditions.contains(conditionId);
			}

			// Nothing when the engine does not answer this condition.
			std::optional<bool> Evaluate(uint32_t conditionId, uint32_t agentId) const {
				const auto it = mConditions.find(conditionId);
				if (it == mConditions.end()) {
					return std::nullopt;
				}
				return it->second && it->second(agentId);
			}

		private:
			std::unordered_map<uint32_t, Condition> mConditions;
	};
}

#endif
