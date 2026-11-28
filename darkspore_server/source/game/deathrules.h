#ifndef _GAME_DEATHRULES_HEADER
#define _GAME_DEATHRULES_HEADER

// Include
#include <algorithm>
#include <cstdint>
#include <optional>
#include <unordered_map>

// Game
namespace Game {
	// Whether an NPC's running cast ends when the NPC dies. The client's creature tree hands a dead agent
	// to its death leaf (0xa21160), and the tree runner stops the leaf that held the agent before
	// (0xa329b0). For a cast the brain started that is the ability action type's stop (0x1180b30 ->
	// 0xa20dd0 -> 0x9e12d0), which ends a requiresAgent cast (+0x2c, a copy of definition +0x5a) at once,
	// or at its next resume when it is the one running. A script's request of a requiresAgent ability is
	// queued on the brain (0x9e1540 -> 0xa20c30), which a corpse never serves. finishOnDeath (definition
	// +0x152) is what holds the death leaf off (0x9def90). In the game data only modifiers set it
	// (knockbacks, pulls, resurrects), so for a cast it only leaves room for one that would.
	// The stop skips a cast whose +0x2c is clear: nAbility.ReleaseAgent (0xa65360) clears it, so a cast
	// that let go of its agent (FourShotHail after its 0.17 s, NocturnaBasicHealthDrain, Split) runs on
	// after the agent's death. requiresAgent here is the cast's +0x2c: the definition's flag while the
	// cast has not released its agent.
	// INFERRED: that EA's server thought on every update, so the cast ended at the death itself. The
	// game's data hints at a short window where it did not: CitadelMinionSuicide_Suicide looks at its own
	// agent's hit points after its wait and gives up at 0 or less, which a cast already ended at the death
	// would never need. Ending at the death is a deliberate tightening of that window; the 1-1 Blinks that
	// teleported corpses ran 0.45-3.2 s after the death, far past any think.
	// INFERRED: the client stops only the one cast its brain started (blackboard +0x23c); the server ends
	// every unreleased requiresAgent cast of the agent. A mob's requiresAgent casts reach it through its
	// brain (its gambits, or a script's request queued on it, 0x9e1540 -> 0xa20c30), so the one holding
	// the agent is the brain's.
	constexpr bool EndsWithAgentDeath(bool requiresAgent, bool finishOnDeath) {
		return requiresAgent && !finishOnDeath;
	}

	// Whether a modifier asked for on an agent that is already dead is refused. The killing hit's own
	// debuffs (Death's Embrace's fear, Pummel's silence) are requested after the death, which already
	// ended the agent's OnAgentDeath modifiers, so they stayed on the corpse and the fear walked it.
	// INFERRED, and not what the client's request path does (0xa65600 -> 0x9e16c0 -> 0x9e0fb0 checks no
	// health): there the new requiresAgent modifier re-runs the agent's brain at once, whose death leaf
	// freezes the corpse before the modifier's first step. Refusing gives the client the same still body
	// without the modifier's effect. A modifier meant for corpses (BeingRepaired, OnAgentDestroyed) and
	// one that finishes on death are left alone.
	constexpr bool CorpseRefusesModifier(bool endsOnAgentDeath, bool finishOnDeath) {
		return endsOnAgentDeath && !finishOnDeath;
	}

	// How long nBehavior_Death keeps a body: WaitForHitpointsAbove(agent, 0, npcFadeOut = 10), whose
	// timer SetDeathTimer sets again (a repair: 10 s), then the fadeaway effect and
	// WaitForFadeOutInXSeconds(fadeTime = 5), then MarkForDelete. The server's own corpse list is only a
	// fallback for such a body, after the behavior's own end; the margin is the server's (INFERRED).
	constexpr uint64_t deathBehaviorHoldMs = 10000;
	constexpr uint64_t deathBehaviorFadeMs = 5000;
	constexpr uint64_t deathBehaviorMarginMs = 1000;

	// deathTimerEndMs: the game time the death timer runs out, 0 when none was set.
	constexpr uint64_t ScriptedCorpseDeadline(uint64_t deathMs, uint64_t deathTimerEndMs) {
		return std::max(deathMs + deathBehaviorHoldMs, deathTimerEndMs) + deathBehaviorFadeMs + deathBehaviorMarginMs;
	}

	// KillCredit
	// Which player an enemy's death was counted for on the end-of-level panel (PlanetData kills). A
	// revived enemy gives its kill back, so killing it again counts it once. INFERRED: the client only
	// shows the number the server sends, so whether EA's server counted a re-kill once is not known.
	class KillCredit {
		public:
			void OnKill(uint32_t id, uint8_t player) {
				mKilledBy[id] = player;
			}

			// The player whose kill the revive takes back, if one was counted.
			std::optional<uint8_t> OnRevived(uint32_t id) {
				const auto it = mKilledBy.find(id);
				if (it == mKilledBy.end()) {
					return std::nullopt;
				}
				const auto player = it->second;
				mKilledBy.erase(it);
				return player;
			}

			// Ids are used again: an object that goes, or dies by no player's hand, holds no kill.
			void Forget(uint32_t id) {
				mKilledBy.erase(id);
			}

		private:
			std::unordered_map<uint32_t, uint8_t> mKilledBy;
	};
}

#endif
