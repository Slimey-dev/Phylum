
// Include
#include "account.h"

#include "game/xptable.h"
#include "utils/functions.h"

#include <algorithm>

// SporeNet
namespace SporeNet {
	void Account::Read(const pugi::xml_node& node) {
		auto account = node.child("account");
		if (!account) {
			return;
		}

		tutorialCompleted = utils::xml_get_text_node(account, "tutorial_completed") == "Y";
		grantAllAccess = utils::xml_get_text_node<uint32_t>(account, "grant_all_access");
		grantOnlineAccess = utils::xml_get_text_node<uint32_t>(account, "grant_online_access");

		chainProgression = utils::xml_get_text_node<uint32_t>(account, "chain_progression");
		creatureRewards = utils::xml_get_text_node<uint32_t>(account, "creature_rewards");

		currentGameId = utils::xml_get_text_node<uint32_t>(account, "current_game_id");
		currentPlaygroupId = utils::xml_get_text_node<uint32_t>(account, "current_playgroup_id");

		defaultDeckPveId = utils::xml_get_text_node<uint32_t>(account, "default_deck_pve_id");
		defaultDeckPvpId = utils::xml_get_text_node<uint32_t>(account, "default_deck_pvp_id");

		// Values the client can show (game/xptable.h): the level in 1..100, the XP inside that level's
		// range of the client's table. A level-100 account with 10000 XP (the old registration) shows
		// level 6 wherever the client derives the level from the XP.
		const auto storedLevel = utils::xml_get_text_node<uint32_t>(account, "level");
		level = Game::XpTable::NormaliseLevel(storedLevel);
		xp = Game::XpTable::NormaliseXp(storedLevel, utils::xml_get_text_node<uint32_t>(account, "xp"));
		dna = utils::xml_get_text_node<uint32_t>(account, "dna");
		avatarId = std::clamp<uint32_t>(utils::xml_get_text_node<uint32_t>(account, "avatar_id"), 0, 16);
		id = utils::xml_get_text_node<int64_t>(account, "id");

		newPlayerInventory = utils::xml_get_text_node<uint32_t>(account, "new_player_inventory");
		newPlayerProgress = utils::xml_get_text_node<uint32_t>(account, "new_player_progress");

		cashoutBonusTime = utils::xml_get_text_node<uint32_t>(account, "cashout_bonus_time");
		starLevel = utils::xml_get_text_node<uint32_t>(account, "star_level");

		unlockCatalysts = utils::xml_get_text_node<uint32_t>(account, "unlock_catalysts");
		unlockDiagonalCatalysts = utils::xml_get_text_node<uint32_t>(account, "unlock_diagonal_catalysts");
		unlockFuelTanks = utils::xml_get_text_node<uint32_t>(account, "unlock_fuel_tanks");
		unlockInventoryIdentify = utils::xml_get_text_node<uint32_t>(account, "unlock_inventory");
		unlockPveDecks = utils::xml_get_text_node<uint32_t>(account, "unlock_pve_decks");
		unlockPvpDecks = utils::xml_get_text_node<uint32_t>(account, "unlock_pvp_decks");
		unlockStats = utils::xml_get_text_node<uint32_t>(account, "unlock_stats");
		unlockInventoryIdentify = utils::xml_get_text_node<uint32_t>(account, "unlock_inventory_identify");
		unlockEditorFlairSlots = utils::xml_get_text_node<uint32_t>(account, "unlock_editor_flair_slots");

		upsell = utils::xml_get_text_node<uint32_t>(account, "upsell");

		capLevel = utils::xml_get_text_node<uint32_t>(account, "cap_level");
		capProgression = utils::xml_get_text_node<uint32_t>(account, "cap_progression");
	}

	void Account::Write(pugi::xml_node& node) const {
		utils::xml_add_text_node(node, "tutorial_completed", tutorialCompleted ? "Y" : "N");
		utils::xml_add_text_node(node, "chain_progression", chainProgression);
		utils::xml_add_text_node(node, "creature_rewards", creatureRewards);
		utils::xml_add_text_node(node, "current_game_id", currentGameId);
		utils::xml_add_text_node(node, "current_playgroup_id", currentPlaygroupId);
		utils::xml_add_text_node(node, "default_deck_pve_id", defaultDeckPveId);
		utils::xml_add_text_node(node, "default_deck_pvp_id", defaultDeckPvpId);
		utils::xml_add_text_node(node, "dna", dna);
		utils::xml_add_text_node(node, "level", level);
		utils::xml_add_text_node(node, "avatar_id", avatarId);
		utils::xml_add_text_node(node, "id", id);
		utils::xml_add_text_node(node, "new_player_inventory", newPlayerInventory);
		utils::xml_add_text_node(node, "new_player_progress", newPlayerProgress);
		utils::xml_add_text_node(node, "cashout_bonus_time", cashoutBonusTime);
		utils::xml_add_text_node(node, "star_level", starLevel);
		utils::xml_add_text_node(node, "unlock_catalysts", unlockCatalysts);
		utils::xml_add_text_node(node, "unlock_diagonal_catalysts", unlockDiagonalCatalysts);
		utils::xml_add_text_node(node, "unlock_fuel_tanks", unlockFuelTanks);
		utils::xml_add_text_node(node, "unlock_inventory", unlockInventoryIdentify);
		utils::xml_add_text_node(node, "unlock_pve_decks", unlockPveDecks);
		utils::xml_add_text_node(node, "unlock_pvp_decks", unlockPvpDecks);
		utils::xml_add_text_node(node, "unlock_stats", unlockStats);
		utils::xml_add_text_node(node, "unlock_inventory_identify", unlockInventoryIdentify);
		utils::xml_add_text_node(node, "unlock_editor_flair_slots", unlockEditorFlairSlots);
		utils::xml_add_text_node(node, "upsell", upsell);
		utils::xml_add_text_node(node, "xp", xp);
		utils::xml_add_text_node(node, "grant_all_access", grantAllAccess ? 1 : 0);
		// utils::xml_add_text_node(node, "grant_online_access", grantOnlineAccess ? 1 : 0);
		utils::xml_add_text_node(node, "cap_level", capLevel);
		utils::xml_add_text_node(node, "cap_progression", capProgression);
	}

}
