
#ifndef _GAME_CAMPAIGNRUN_HEADER
#define _GAME_CAMPAIGNRUN_HEADER

// Include
#include <cstdint>
#include <optional>
#include <vector>

// Game
namespace Game {
	// The campaign's rules for a chain run (docs/campaign.md), pure.
	namespace CampaignRun {
		// The levels won in one run, as the vote's byte 0x10 carries it. INFERRED clamp of 5, as Phylum
		// always had it ("Client limit of 5 planets in 1 run").
		constexpr uint8_t maxWon = 5;
		uint8_t ClampWon(uint32_t won);

		// The level a Continue goes to: index + 1 up to 72; none after 72 and none after the tutorial
		// (index 0), which is not a chain level (INFERRED).
		std::optional<uint32_t> NextIndex(uint32_t index);

		// Whether this is a first visit for the party: the client's director takes firstTimeConfig when
		// a player's progress (player+0x125c, chain_progression) is below the difficulty (0x9fc445), for
		// any player in the game.
		bool IsFirstVisit(uint32_t index, const std::vector<uint32_t>& progressions);

		// Whether Continue may go from `current` to `next`: there is a next index, its level was prepared,
		// and it is in the same difficulty tier unless acrossTiers. Crossing a tier (24 -> 25, 48 -> 49)
		// needs the Warp Drive Upgrade (SporeLabsChainLevelSelect 0x0af8dee8); INFERRED that no account
		// has one, so it is refused by default (CHAIN_ACROSS_TIERS).
		bool ContinueAllowed(uint32_t current, std::optional<uint32_t> next, bool prepared, bool acrossTiers);

		// The vote's chain cap (byte 0x49): 0 when Continue is not allowed (the client forces Cash Out);
		// 5, which the client reads as unlimited, with CHAIN_UNLIMITED; else the account's
		// unlock_fuel_tanks capped at 5, the Ship Engine Upgrade (0x0af8ea87..89). The rule, the == 5 test
		// and the unlock table are the client's; INFERRED that the original server put unlock_fuel_tanks
		// there.
		uint32_t ChainCap(bool continueAllowed, bool unlimited, uint32_t fuelTanks);
	}
}

#endif
