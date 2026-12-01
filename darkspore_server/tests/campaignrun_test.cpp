// Include
#include "game/campaignrun.h"

#include <doctest/doctest.h>

using namespace Game;

TEST_CASE("ChainCap is 0, 5 or the account's engine upgrade") {
	CHECK(CampaignRun::ChainCap(true, true, 1) == 5);
	CHECK(CampaignRun::ChainCap(true, false, 1) == 1);
	CHECK(CampaignRun::ChainCap(true, false, 3) == 3);
	CHECK(CampaignRun::ChainCap(true, false, 9) == 5);
	CHECK(CampaignRun::ChainCap(false, true, 5) == 0);
	CHECK(CampaignRun::ChainCap(false, false, 5) == 0);
}

TEST_CASE("Continue stays in its tier unless acrossTiers, and needs a prepared next level") {
	CHECK(CampaignRun::ContinueAllowed(1, 2, true, false));
	CHECK(CampaignRun::ContinueAllowed(23, 24, true, false));
	CHECK_FALSE(CampaignRun::ContinueAllowed(24, 25, true, false));
	CHECK(CampaignRun::ContinueAllowed(24, 25, true, true));
	CHECK_FALSE(CampaignRun::ContinueAllowed(48, 49, true, false));
	CHECK(CampaignRun::ContinueAllowed(48, 49, true, true));
	CHECK(CampaignRun::ContinueAllowed(25, 26, true, false));
	CHECK_FALSE(CampaignRun::ContinueAllowed(1, std::nullopt, true, true));
	CHECK_FALSE(CampaignRun::ContinueAllowed(1, 2, false, true));
}

TEST_CASE("NextIndex ends at 72 and after the tutorial") {
	CHECK(CampaignRun::NextIndex(1) == 2u);
	CHECK(CampaignRun::NextIndex(24) == 25u);
	CHECK(CampaignRun::NextIndex(71) == 72u);
	CHECK_FALSE(CampaignRun::NextIndex(72).has_value());
	CHECK_FALSE(CampaignRun::NextIndex(0).has_value());
	CHECK_FALSE(CampaignRun::NextIndex(200).has_value());
}

TEST_CASE("Levels won clamp at 5") {
	CHECK(CampaignRun::ClampWon(0) == 0);
	CHECK(CampaignRun::ClampWon(4) == 4);
	CHECK(CampaignRun::ClampWon(5) == 5);
	CHECK(CampaignRun::ClampWon(9) == 5);
}

TEST_CASE("A first visit is any player's progression below the index") {
	CHECK(CampaignRun::IsFirstVisit(2, { 0 }));
	CHECK_FALSE(CampaignRun::IsFirstVisit(1, { 1 }));
	CHECK(CampaignRun::IsFirstVisit(2, { 5, 0 }));
	CHECK_FALSE(CampaignRun::IsFirstVisit(2, { 5, 2 }));
	CHECK(CampaignRun::IsFirstVisit(1, { 0 }));
}
