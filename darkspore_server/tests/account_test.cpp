
// Include
#include "sporenet/account.h"
#include "sporenet/part.h"

#include <doctest/doctest.h>
#include <pugixml.hpp>

#include <sstream>
#include <string>

using namespace SporeNet;

namespace {
	// An account in base4's format: every key a@a.xml's <account> has, in Account::Write's order, with
	// made-up values (no value from the user's file), and three parts.
	const char* base4Account = R"(<user>
	<name>tester</name>
	<account>
		<tutorial_completed>Y</tutorial_completed>
		<chain_progression>3</chain_progression>
		<creature_rewards>100</creature_rewards>
		<current_game_id>1</current_game_id>
		<current_playgroup_id>1</current_playgroup_id>
		<default_deck_pve_id>1</default_deck_pve_id>
		<default_deck_pvp_id>1</default_deck_pvp_id>
		<dna>12345</dna>
		<level>7</level>
		<avatar_id>10</avatar_id>
		<id>424242</id>
		<new_player_inventory>1</new_player_inventory>
		<new_player_progress>9500</new_player_progress>
		<cashout_bonus_time>1</cashout_bonus_time>
		<star_level>10</star_level>
		<unlock_catalysts>1</unlock_catalysts>
		<unlock_diagonal_catalysts>1</unlock_diagonal_catalysts>
		<unlock_fuel_tanks>1</unlock_fuel_tanks>
		<unlock_inventory>2500</unlock_inventory>
		<unlock_pve_decks>2</unlock_pve_decks>
		<unlock_pvp_decks>1</unlock_pvp_decks>
		<unlock_stats>1</unlock_stats>
		<unlock_inventory_identify>2500</unlock_inventory_identify>
		<unlock_editor_flair_slots>1</unlock_editor_flair_slots>
		<upsell>1</upsell>
		<xp>14000</xp>
		<grant_all_access>1</grant_all_access>
		<cap_level>0</cap_level>
		<cap_progression>0</cap_progression>
	</account>
	<parts>
		<part>
			<is_flair>0</is_flair>
			<cost>1</cost>
			<creature_id>0</creature_id>
			<level>5</level>
			<market_status>1</market_status>
			<rarity>1</rarity>
			<status>0</status>
			<usage>1</usage>
			<creation_date>0</creation_date>
			<rigblock_asset_id>1</rigblock_asset_id>
			<prefix_asset_id>0</prefix_asset_id>
			<prefix_secondary_asset_id>0</prefix_secondary_asset_id>
			<suffix_asset_id>0</suffix_asset_id>
		</part>
		<part>
			<is_flair>1</is_flair>
			<cost>30</cost>
			<creature_id>5</creature_id>
			<level>16</level>
			<market_status>1</market_status>
			<rarity>6</rarity>
			<status>2</status>
			<usage>1</usage>
			<creation_date>1764374400</creation_date>
			<rigblock_asset_id>10302</rigblock_asset_id>
			<prefix_asset_id>141</prefix_asset_id>
			<prefix_secondary_asset_id>0</prefix_secondary_asset_id>
			<suffix_asset_id>10218</suffix_asset_id>
		</part>
		<part>
			<is_flair>0</is_flair>
			<cost>1</cost>
			<creature_id>0</creature_id>
			<level>5</level>
			<market_status>1</market_status>
			<rarity>2</rarity>
			<status>0</status>
			<usage>1</usage>
			<creation_date>0</creation_date>
			<rigblock_asset_id>1573</rigblock_asset_id>
			<prefix_asset_id>0</prefix_asset_id>
			<prefix_secondary_asset_id>0</prefix_secondary_asset_id>
			<suffix_asset_id>5</suffix_asset_id>
		</part>
	</parts>
</user>)";

	std::string Text(const pugi::xml_node& node) {
		std::ostringstream out;
		node.print(out, "\t", pugi::format_default, pugi::encoding_latin1);
		return out.str();
	}
}

TEST_CASE("a base4 account file round-trips through the moved Account") {
	pugi::xml_document original;
	REQUIRE(original.load_string(base4Account));
	const auto user = original.child("user");

	Account account;
	account.Read(user);
	CHECK(account.tutorialCompleted);
	CHECK(account.chainProgression == 3);
	CHECK(account.dna == 12345);
	CHECK(account.level == 7);
	CHECK(account.id == 424242);
	CHECK(account.unlockInventoryIdentify == 2500);
	CHECK(account.grantAllAccess);

	Parts parts;
	parts.Read(user);
	REQUIRE(parts.size() == 3);

	// Written again, the <account> and <parts> nodes are the file's, byte for byte.
	pugi::xml_document saved;
	auto savedUser = saved.append_child("user");
	auto savedAccount = savedUser.append_child("account");
	account.Write(savedAccount);
	parts.Write(savedUser);
	CHECK(Text(savedUser.child("account")) == Text(user.child("account")));
	CHECK(Text(savedUser.child("parts")) == Text(user.child("parts")));

	// And read back, the same values.
	Account reread;
	reread.Read(savedUser);
	CHECK(reread.xp == account.xp);
	CHECK(reread.level == account.level);
	CHECK(reread.unlockInventoryIdentify == account.unlockInventoryIdentify);
	Parts rereadParts;
	rereadParts.Read(savedUser);
	REQUIRE(rereadParts.size() == 3);
	CHECK(rereadParts.GetPart(1).GetSuffixId() == 10218);
	CHECK(rereadParts.GetPart(1).GetPrefixId() == 141);
	CHECK(rereadParts.GetPart(1).GetRarity() == StoredPartRarity::Rarified);
	CHECK(rereadParts.GetPart(1).GetEquippedToCreatureId() == 5);
	CHECK(rereadParts.GetPart(1).IsFlair());
}
