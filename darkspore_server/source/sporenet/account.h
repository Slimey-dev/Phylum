
#ifndef _SPORENET_ACCOUNT_HEADER
#define _SPORENET_ACCOUNT_HEADER

// Include
#include <cstdint>
#include <pugixml.hpp>

// SporeNet
namespace SporeNet {
	// Account
	// The <account> part of a user file, and of the web API's account reply (User::WriteAccountAPI writes
	// it too). Read and written here so the account file can be tested without the User (and the game)
	// around it. Unchanged from base4, including unlock_inventory: it is written (and so served) from
	// unlockInventoryIdentify, and read back into it, so unlockInventory never comes back from a file.
	// Left so on purpose: the client has only ever been served that value (2500 or 180 + 30n), and a
	// registration's unlockInventory is 1, which served as the inventory size could shrink a new
	// account's inventory. A base4 file always holds the same value under both keys, so it round-trips.
	struct Account {
		bool tutorialCompleted = false;
		bool grantAllAccess = false;
		bool grantOnlineAccess = false;

		int64_t id = 1;

		uint32_t chainProgression = 0;
		uint32_t creatureRewards = 0;

		uint32_t currentGameId = 1;
		uint32_t currentPlaygroupId = 1;

		uint32_t defaultDeckPveId = 1;
		uint32_t defaultDeckPvpId = 1;

		uint32_t level = 1;
		uint32_t xp = 0;
		uint32_t dna = 0;
		uint32_t avatarId = 0;

		uint32_t newPlayerInventory = 0;
		uint32_t newPlayerProgress = 0;

		uint32_t cashoutBonusTime = 0;
		uint32_t starLevel = 0;

		uint32_t unlockCatalysts = 0;
		uint32_t unlockDiagonalCatalysts = 0;
		uint32_t unlockInventory = 0;
		uint32_t unlockFuelTanks = 0;
		uint32_t unlockPveDecks = 0;
		uint32_t unlockPvpDecks = 0;
		uint32_t unlockStats = 0;
		uint32_t unlockInventoryIdentify = 0;
		uint32_t unlockEditorFlairSlots = 0;

		uint32_t upsell = 0;

		uint32_t capLevel = 0;
		uint32_t capProgression = 0;

		void Read(const pugi::xml_node& node);
		void Write(pugi::xml_node& node) const;
	};

}

#endif
