
// Include
#include "user.h"
#include "accountid.h"
#include "storagefile.h"
#include "instance.h"

#include "game/config.h"
#include "game/xptable.h"
#include "blaze/component/associationcomponent.h"
#include "utils/functions.h"

#include <algorithm>
#include <iostream>
#include <array>
#include <filesystem>

/*
<feed>
	<count>20</count>
	<total>161</total>
	<items>
		<item>
		<account_id>386571374</account_id>
		<id>1803</id>
		<message_id>2</message_id>
		<metadata>3524487169;1002340</metadata>
		<name>maxisjohn</name>
		<time>1296011517</time>
		</item>
		<item>
		<account_id>386571374</account_id>
		<id>1802</id>
		<message_id>2</message_id>
		<metadata>2128242117;1002339</metadata>
		<name>maxisjohn</name>
		<time>1296011487</time>
		</item>
		<item>
		<account_id>386571374</account_id>
		<id>1798</id>
		<message_id>3</message_id>
		<metadata>8</metadata>
		<name>maxisjohn</name>
		<time>1296008728</time>
		</item>
		<item>
		<account_id>386573487</account_id>
		<id>1773</id>
		<message_id>1</message_id>
		<metadata>Synesthesiac</metadata>
		<name>somegamerdood</name>
		<time>1295961120</time>
		</item>
		<item>
		<account_id>386573487</account_id>
		<id>1772</id>
		<message_id>1</message_id>
		<metadata>MaxisJohn</metadata>
		<name>somegamerdood</name>
		<time>1295961116</time>
		</item>
	</items>
</feed>
*/

// SporeNet
namespace SporeNet {
	// Account
	// Feed
	void Feed::Read(const pugi::xml_node& node) {
		auto feed = node.child("feed");
		if (!feed) {
			return;
		}

		auto items = feed.child("items");
		if (!items) {
			return;
		}

		for (const auto& item : items) {
			decltype(auto) feedItem = mItems.emplace_back();
			feedItem.accountId = utils::xml_get_text_node<uint32_t>(item, "account_id");
			feedItem.id = utils::xml_get_text_node<uint32_t>(item, "id");

			auto messageId = utils::xml_get_text_node<FeedMessageType>(item, "message_id");
			switch (messageId) {
				case FeedMessageType::Friend: // metadata = friend account id
				case FeedMessageType::Creature: // metadata = creature_id;localized_name_id
				case FeedMessageType::Upgrade: // metadata = maybe upgrade id?
					feedItem.messageId = messageId;
					break;
			}

			feedItem.metadata = utils::xml_get_text_node(item, "metadata");
			feedItem.name = utils::xml_get_text_node(item, "name");
			feedItem.timestamp = utils::xml_get_text_node<uint64_t>(item, "time");
		}
	}

	void Feed::Write(pugi::xml_node& node) const {
		auto feed = node.append_child("feed");
		if (mItems.empty()) {
			return;
		}

		auto items = feed.append_child("items");
		for (const auto& feedItem : mItems) {
			auto item = items.append_child("item");
			utils::xml_add_text_node(item, "account_id", feedItem.accountId);
			utils::xml_add_text_node(item, "id", feedItem.id);
			utils::xml_add_text_node(item, "message_id", feedItem.messageId);
			utils::xml_add_text_node(item, "metadata", feedItem.metadata);
			utils::xml_add_text_node(item, "name", feedItem.name);
			utils::xml_add_text_node(item, "time", feedItem.timestamp);
		}
	}

	// User
	User::User(const std::string& username) : mUsername(username) {
		// Empty
	}

	User::User(const std::string& name, const std::string& username, const std::string& password) : mName(name), mUsername(username), mPassword(password) {
		// Empty
	}

	User::~User() {
		// Empty
	}

	bool User::UpdateState(uint32_t newState) {
		if (mState != newState) {
			mState = newState;
			return true;
		}
		return false;
	}

	CreaturePtr User::GetCreatureById(uint32_t id) const {
		for (const auto& creature : mCreatures) {
			if (creature->GetId() == id) {
				return creature;
			}
		}
		return nullptr;
	}

	uint32_t User::UnlockCreature(uint32_t templateId) {
		if (mAccount.creatureRewards > 0) {
			mAccount.creatureRewards--;
			return mCreatures.Add(templateId);
		}
		return 0;
	}

	const std::vector<SquadPtr>& User::GetSquads() const {
		return mSquads;
	}

	SquadPtr User::GetSquadById(uint32_t id) const {
		for (const auto& squad : mSquads) {
			if (squad->GetId() == id) {
				return squad;
			}
		}
		return nullptr;
	}

	void User::ResetSquads() {
		mSquads.clear();

		auto& squad1 = mSquads.emplace_back(std::make_shared<Squad>());
		squad1->Reset(1);

		auto& squad2 = mSquads.emplace_back(std::make_shared<Squad>());
		squad2->Reset(2);

		auto& squad3 = mSquads.emplace_back(std::make_shared<Squad>());
		squad3->Reset(3);
	}

	void User::UpdateSquad(uint32_t slot, const std::string& creatureStringList, bool pvp) {
		auto squad = GetSquadById(slot);
		if (!squad) {
			// Squad doesn't exist.
			return;
		}

		auto creatureIds = utils::explode_string(creatureStringList, ',');

		uint8_t creatureIndex = 0;
		for (const auto& idString : creatureIds) {
			auto id = utils::to_number<uint32_t>(idString);
			if (id == 0) {
				continue;
			}

			auto creature = mCreatures.Get(id);
			if (creature) {
				squad->SetCreatureId(creatureIndex++, creature->GetId());
			}
			/*
			else {
				auto templateCreature = SporeNet::Get().GetTemplateDatabase().Get(id);
				if (templateCreature) {

				}
			}
			*/
		}
	}

	bool User::UnlockUpgrade(uint32_t unlockId) {
		constexpr std::array<uint32_t, 64> unlockCost {
			0,

			// Catalysts
			2000, 6000, 16000,
			30000, 80000, 150000,

			// Catalyst diagonal bonus
			300000,

			// Stats
			200, 350, 500,
			700, 900, 1200,
			1600, 4000, 8000,
			13000, 19000, 29000,
			42000, 57000, 76000,
			100000, 160000, 250000,
			
			// Inventory
			5000, 25000, 50000,
			100000, 200000, 400000,
			1000000, 2500000, 5000000,
			10000000,

			// PVE Squads
			500, 4000,

			// PVP Unlock
			0,

			// Nothing
			0, 0, 0,

			// Ship fuel tanks
			400, 1200, 4000,

			// Nothing
			0,

			// Editor detail slots
			1000, 5000, 10000,

			// Inventory (again)
			200, 600, 1200,
			20000000
		};

		if (unlockId >= unlockCost.size()) {
			return false;
		}

		const auto cost = unlockCost[unlockId];
		if (cost > mAccount.dna) {
			return false;
		}

		mAccount.dna -= cost;
		switch (unlockId) {
			// Catalysts
			case 1: case 2: case 3:
			case 4: case 5: case 6: {
				mAccount.unlockCatalysts = unlockId - 1 + 4;
				break;
			}

			// Catalyst diagonal bonus
			case 7: {
				mAccount.unlockDiagonalCatalysts = 1;
				break;
			}
			
			// Stats
			case 8: case 9: case 10:
			case 11: case 12: case 13:
			case 14: case 15: case 16:
			case 17: case 18: case 19:
			case 20: case 21: case 22:
			case 23: case 24: case 25: {
				mAccount.unlockStats = unlockId - 8 + 1;
				break;
			}

			// Inventory
			case 26: case 27: case 28:
			case 29: case 30: case 31:
			case 32: case 33: case 34:
			case 35: {
				mAccount.unlockInventory = unlockId - 26 + 4;
				mAccount.unlockInventoryIdentify = 180 + 30 * mAccount.unlockInventory;
				break;
			}

			// PVE Squads
			case 36: case 37: {
				// TODO: make squads solution better
				mAccount.unlockPveDecks = unlockId - 36 + 2;
				// mSquads.Create();
				break;
			}

			// PVP Unlock
			case 38: {
				mAccount.unlockPvpDecks = 1;
				break;
			}

			// Ship engine
			case 42: case 43: case 44: {
				mAccount.unlockFuelTanks = unlockId - 42 + 3;
				break;
			}

			// Editor detail slots
			case 46: case 47: case 48: {
				mAccount.unlockEditorFlairSlots = unlockId - 46 + 4;
				break;
			}

			// Inventory (again)
			case 49: case 50: case 51: {
				mAccount.unlockInventory = unlockId - 49 + 1;
				mAccount.unlockInventoryIdentify = 180 + 30 * mAccount.unlockInventory;
				break;
			}

			case 52: {
				mAccount.unlockInventory = unlockId - 52 + 14;
				mAccount.unlockInventoryIdentify = 180 + 30 * mAccount.unlockInventory;
				break;
			}

			default:
				break;
		}

		return true;
	}

	void User::AddPart(Part part) {
		mParts.AddPart(part);
	}

	// Rooms
	const RoomPtr& User::GetRoom() const {
		return mRoom;
	}

	void User::SetRoom(const RoomPtr& room) {
		mRoom = room;
	}

	// Storage
	void User::Logout() {
		SporeNet::Get().GetUserManager().RemoveUser(mUsername);
		CommitRewardsOnLeave("logout (blaze)");
		Save();
	}

	size_t User::CommitRewardsOnLeave(const char* where) {
		if (!Game::Config::GetBool(Game::CONFIG_SAVE_REWARDS)) {
			return 0;
		}
		return CommitRewards(true, where);
	}

	std::string User::FilePath() const {
		// A check's user lives in storage/check (StorageFile's check mode refuses any other place).
		if (StorageFile::CheckMode()) {
			return (StorageFile::CheckFolder() / (mUsername + ".xml")).string();
		}
		return Game::Config::Get(Game::CONFIG_STORAGE_PATH) + "user/" + mUsername + ".xml";
	}

	size_t User::CommitRewards(bool save, const char* where) {
		if (mRewards.Pending() == 0) {
			return 0;
		}
		// The never-overwritten copy of the account as it was before any reward, first: without it nothing
		// is committed (the grants wait in the mailbox), so no save can carry rewards without that copy.
		std::string error;
		if (save && !StorageFile::SaveFirstBackup(FilePath(), "pre-loot", &error)) {
			std::cout << "LOOT commit at " << where << ": no pre-loot copy (" << error << "); nothing committed" << std::endl;
			return 0;
		}
		const auto before = mParts.size();
		const auto applied = mRewards.Commit(mAccount, mParts);
		std::cout << "LOOT commit at " << where << ": grants=" << applied << " dna=" << mAccount.dna << " level=" << mAccount.level
			<< " xp=" << mAccount.xp << " parts=" << before << "->" << mParts.size();
		if (Game::Config::GetBool(Game::CONFIG_SAVE_PROGRESSION)) {
			std::cout << " chain_progression=" << mAccount.chainProgression;
		}
		std::cout << std::endl;
		if (applied > 0 && save && !Save()) {
			std::cout << "LOOT commit: the account could not be saved" << std::endl;
		}
		return applied;
	}

	bool User::Load() {
		std::string filepath = FilePath();

		pugi::xml_document document;
		if (!document.load_file(filepath.c_str())) {
			return false;
		}

		if (auto docUser = document.child("user")) {
			mName = utils::xml_get_text_node(docUser, "name");
			mPassword = utils::xml_get_text_node(docUser, "password"); // Hash this later?

			mAccount.Read(docUser);
			mCreatures.Read(docUser);
			if (auto docSquads = docUser.child("squads")) {
				for (const auto& docSquad : docSquads) {
					auto squad = std::make_shared<Squad>();
					if (squad->Read(docSquad)) {
						mSquads.push_back(std::move(squad));
					}
				}
			}

			mFeed.Read(docUser);
			mParts.Read(docUser);
			/*
			for (uint16_t i = 0x7F; i < 0xFF; ++i) {
				Part part(267 + (i++));
				part.SetCreationDate(utils::get_unix_time() + i);
				part.SetIsFlair(false);
				part.SetMarketStatus(1);
				part.SetCost(1000);
				part.SetLevel(30);
				part.SetRarity(StoredPartRarity::Uncommon);
				part.SetStatus(i);
				part.SetUsage(1);

				mParts.data().push_back(std::move(part));
			}
			*/
		}

		return true;
	}

	bool User::Save() {
		std::string filepath = FilePath();

		pugi::xml_document document;
		if (auto docUser = document.append_child("user")) {
			utils::xml_add_text_node(docUser, "name", mName);
			utils::xml_add_text_node(docUser, "password", mPassword);

			if (auto docAccount = docUser.append_child("account")) {
				mAccount.Write(docAccount);
			}

			mCreatures.Write(docUser);
			if (auto docSquads = docUser.append_child("squads")) {
				for (const auto& squad : mSquads) {
					squad->Write(docSquads);
				}
			}

			mFeed.Write(docUser);
			mParts.Write(docUser);
		}

		// Atomic, with one .bak of the old file per server run (storagefile.h).
		std::string error;
		if (!StorageFile::Save(document, filepath, &error)) {
			std::cout << "Could not save " << filepath << ": " << error << std::endl;
			return false;
		}
		return true;
	}

	bool User::IsFriend(const User& user) const {
		auto it = mAssociationLists.find(Blaze::AssociationListId::Friend);
		if (it == mAssociationLists.end()) {
			return false;
		}

		const auto& friendList = it->second;
		for (const auto& memberInfo : friendList.memberList) {
			const auto& memberId = memberInfo.id;
			if (memberId.id == user.get_account().id) {
				return true;
			}
		}

		return false;
	}

	void User::AddFriendUser(const User& user) {
		if (IsFriend(user)) {
			return;
		}

		auto& friendList = mAssociationLists[Blaze::AssociationListId::Friend];
		auto& memberInfo = friendList.memberList.emplace_back();

		memberInfo.id.id = user.get_account().id;
		memberInfo.id.name = user.get_name();

		memberInfo.time = utils::get_unix_time();
	}

	void User::RemoveFriendUser(const User& user) {
		auto& friendList = mAssociationLists[Blaze::AssociationListId::Friend];
	}

	bool User::IsIgnored(const User& user) const {
		auto it = mAssociationLists.find(Blaze::AssociationListId::Ignore);
		if (it == mAssociationLists.end()) {
			return false;
		}

		const auto& ignoreList = it->second;
		for (const auto& memberInfo : ignoreList.memberList) {
			const auto& memberId = memberInfo.id;
			if (memberId.id == user.get_account().id) {
				return true;
			}
		}

		return false;
	}

	void User::AddIgnoredUser(const User& user) {
		auto& ignoreList = mAssociationLists[Blaze::AssociationListId::Ignore];
	}

	void User::RemoveIgnoredUser(const User& user) {
		auto& ignoreList = mAssociationLists[Blaze::AssociationListId::Ignore];

	}

	void User::WriteAccountAPI(pugi::xml_node& node) const {
		mAccount.Write(node);
	}

	void User::WriteCreaturesAPI(pugi::xml_node& node) const {
		// TODO: 
	}

	void User::WriteSquadsAPI(pugi::xml_node& node) const {
		// Also known as "decks" internally
		auto squadsNode = node.append_child("decks");
		for (const auto& squad : mSquads) {
			if (!squad) {
				continue;
			}

			auto squadNode = squadsNode.append_child("deck");
			utils::xml_add_text_node(squadNode, "name", squad->GetName());
			utils::xml_add_text_node(squadNode, "category", squad->GetCategory());
			utils::xml_add_text_node(squadNode, "id", squad->GetId());
			utils::xml_add_text_node(squadNode, "slot", squad->GetSlot());
			utils::xml_add_text_node(squadNode, "locked", squad->IsLocked() ? 1 : 0);
			
			auto creaturesNode = squadNode.append_child("creatures");
			for (uint32_t creatureId : squad->GetCreatureIds()) {
				const auto& creature = mCreatures.Get(creatureId);
				if (!creature) {
					continue;
				}

				auto creatureNode = creaturesNode.append_child("creature");
				utils::xml_add_text_node(creatureNode, "id", creature->GetId());
				utils::xml_add_text_node(creatureNode, "name", creature->GetName());
				utils::xml_add_text_node(creatureNode, "noun_id", creature->GetNoun());
				utils::xml_add_text_node(creatureNode, "version", creature->GetVersion());
				utils::xml_add_text_node(creatureNode, "gear_score", creature->GetGearScore());
				utils::xml_add_text_node(creatureNode, "item_points", creature->GetItemPoints());
			}
		}
	}

	// UserManager
	UserPtr UserManager::SignUp(const std::string& name, const std::string& username, const std::string& password) {
		UserPtr user;

		auto it = sUsersByEmail.find(username);
		if (it != sUsersByEmail.end()) {
			throw std::runtime_error("There is already a registered user with that e-mail");
		}
		else {
			user = std::make_shared<User>(name, username, password);

			user->get_account().id = NewAccountId();

			std::string filepath = Game::Config::Get(Game::CONFIG_STORAGE_PATH) + "user/" + username + ".xml";
			if (std::filesystem::exists(filepath)) {
				throw std::runtime_error("There is already a registered user with that e-mail");
			}

			if (!user->Save()) {
				throw std::runtime_error("Failed to save new user");
			}
		}

		return user;
	}
	std::tuple<UserPtr, bool, bool> UserManager::Login(const std::string& username, const std::string& password) {
		UserPtr user;

		bool success = false;
		bool alreadyLoggedIn = false;

		auto it = sUsersByEmail.find(username);
		if (it != sUsersByEmail.end()) {
			user = it->second;
			alreadyLoggedIn = true;
		} else {
			user = std::make_shared<User>(username);
			if (user->Load() && user->get_password() == password) {
				success = true;
			}
		}

		if (success) {
			sUsersByEmail.emplace(username, user);
		}

		return std::make_tuple(user, success, alreadyLoggedIn);
	}

	std::vector<UserPtr> UserManager::GetUsers() const {
		// Cache this somewhere
		std::vector<UserPtr> result;
		for (const auto& [_, user] : sUsersByEmail) {
			result.push_back(user);
		}
		return result;
	}

	UserPtr UserManager::GetUserById(int64_t id) const {
		for (const auto& [_, user] : sUsersByEmail) {
			if (user->get_id() == id) {
				return user;
			}
		}
		return nullptr;
	}

	UserPtr UserManager::GetUserByEmail(const std::string& username) const {
		if (auto it = sUsersByEmail.find(username); it != sUsersByEmail.end()) {
			return it->second;
		}
		return nullptr;
	}

	UserPtr UserManager::GetUserByAuthToken(const std::string& authToken) const {
		for (const auto& [_, user] : sUsersByEmail) {
			if (user->get_auth_token() == authToken) {
				return user;
			}
		}
		return nullptr;
	}

	void UserManager::RemoveUser(const std::string& email) {
		auto it = sUsersByEmail.find(email);
		if (it != sUsersByEmail.end()) {
			sUsersByEmail.erase(it);
		}
	}
}
