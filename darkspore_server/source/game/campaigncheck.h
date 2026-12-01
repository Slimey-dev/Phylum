
#ifndef _GAME_CAMPAIGNCHECK_HEADER
#define _GAME_CAMPAIGNCHECK_HEADER

// Include
#include <ostream>
#include <string_view>

// Game
namespace Game {
	// The campaign's self-checks (docs/campaign.md), run by --check-scripts after the modifier checks,
	// each in its own offline instance (GameManager::CreateGame, CreateWorld, StartOffline: no socket).
	// Their "MODIFIER campaign-... good|wrong ..." lines go to the same report as the modifier checks.
	// suite: PHYLUM_CHECK_SUITE. "all" (or unset) and "campaign" run the short campaign checks; "levels"
	// runs the per-level start walk only.
	class CampaignCheck {
		public:
			static void Run(std::ostream& report, std::string_view suite);
	};
}

#endif
