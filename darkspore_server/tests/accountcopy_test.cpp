
// Include
#include "sporenet/account.h"
#include "sporenet/part.h"
#include "sporenet/rewards.h"
#include "sporenet/storagefile.h"
#include "game/lootroll.h"
#include "game/xptable.h"

#include <doctest/doctest.h>
#include <pugixml.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

using namespace SporeNet;

namespace {
	std::string Text(const pugi::xml_node& node) {
		std::ostringstream out;
		node.print(out, "\t", pugi::format_default, pugi::encoding_latin1);
		return out.str();
	}
}

// The user's own account, from a copy (never the file itself): env DARKSPORE_ACCOUNT_COPY names it.
TEST_CASE("the user's account copy round-trips: every account field and every part") {
	const char* copy = std::getenv("DARKSPORE_ACCOUNT_COPY");
	if (!copy) {
		MESSAGE("DARKSPORE_ACCOUNT_COPY is not set; skipped");
		return;
	}
	pugi::xml_document original;
	REQUIRE(original.load_file(copy));
	const auto user = original.child("user");
	REQUIRE(user);

	Account account;
	account.Read(user);
	Parts parts;
	parts.Read(user);
	MESSAGE("parts: " << parts.size() << ", level " << account.level << ", xp " << account.xp << ", dna " << account.dna);
	CHECK(parts.size() == static_cast<size_t>(std::distance(user.child("parts").begin(), user.child("parts").end())));

	pugi::xml_document saved;
	auto savedUser = saved.append_child("user");
	auto savedAccount = savedUser.append_child("account");
	account.Write(savedAccount);
	parts.Write(savedUser);
	CHECK(Text(savedUser.child("account")) == Text(user.child("account")));
	CHECK(Text(savedUser.child("parts")) == Text(user.child("parts")));
}

// One Cash Out's grant (one Special item, 12 DNA) committed to the copy, saved the way the server saves
// (a pre-loot copy first, then the atomic save) into a temporary folder, and read back.
TEST_CASE("a reward committed to the user's account copy survives a save and a reload") {
	const char* copy = std::getenv("DARKSPORE_ACCOUNT_COPY");
	if (!copy) {
		MESSAGE("DARKSPORE_ACCOUNT_COPY is not set; skipped");
		return;
	}
	namespace fs = std::filesystem;
	std::random_device device;
	const auto folder = fs::temp_directory_path() / ("phylum-accountcopy-" + std::to_string(device()));
	fs::create_directories(folder);
	const auto file = folder / "a@a.xml";
	fs::copy_file(copy, file);
	const auto readAll = [](const fs::path& path) {
		std::ifstream in(path, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	};
	const auto originalBytes = readAll(file);

	pugi::xml_document original;
	REQUIRE(original.load_file(file.c_str()));
	auto user = original.child("user");
	Account account;
	account.Read(user);
	Parts parts;
	parts.Read(user);
	const auto partsBefore = parts.size();
	const auto dnaBefore = account.dna;
	const auto xpBefore = account.xp;

	Game::LootItem item;
	item.rigblock = 10302;
	item.suffix = 10218;
	item.itemLevel = 11;
	item.rarity = Game::LootRarity::special;
	RewardGrant grant;
	grant.dna = 12;
	grant.xpGain = 3000;
	grant.parts.push_back(Part::FromLoot(item, 1764374400, 30));
	RewardMailbox mailbox;
	mailbox.Post(std::move(grant));
	REQUIRE(mailbox.Commit(account, parts) == 1);

	// The server's save: the user's other nodes stay as they were (User::Save writes them from the same
	// objects it read them into); here they are copied over, the account and parts written anew.
	REQUIRE(StorageFile::SaveFirstBackup(file, "pre-loot"));
	user.remove_child("account");
	user.remove_child("parts");
	auto accountNode = user.insert_child_after("account", user.child("password"));
	account.Write(accountNode);
	parts.Write(user);
	REQUIRE(StorageFile::Save(original, file));

	CHECK(readAll(fs::path(file.string() + ".pre-loot")) == originalBytes);

	pugi::xml_document reloaded;
	REQUIRE(reloaded.load_file(file.c_str()));
	Account rereadAccount;
	rereadAccount.Read(reloaded.child("user"));
	Parts rereadParts;
	rereadParts.Read(reloaded.child("user"));
	CHECK(rereadParts.size() == partsBefore + 1);
	const auto& earned = rereadParts.GetPart(rereadParts.size() - 1);
	CHECK(earned.GetRarity() == StoredPartRarity::Special);
	CHECK(static_cast<int>(earned.GetRarity()) == 5);
	CHECK(earned.GetRigblockId() == 10302);
	CHECK(earned.GetSuffixId() == 10218);
	CHECK(earned.GetLevel() == 11);
	CHECK(rereadAccount.dna == dnaBefore + 12);
	CHECK(rereadAccount.xp == std::min<uint32_t>(xpBefore + 3000, Game::XpTable::maxClientXp));
	if (xpBefore == Game::XpTable::maxClientXp) {
		CHECK(rereadAccount.xp == xpBefore);
	}
	// Every other part is the copy's.
	Parts originalParts;
	pugi::xml_document originalAgain;
	REQUIRE(originalAgain.load_string(originalBytes.c_str()));
	originalParts.Read(originalAgain.child("user"));
	bool same = true;
	for (size_t i = 0; i < originalParts.size(); ++i) {
		const auto& a = originalParts.GetPart(i);
		const auto& b = rereadParts.GetPart(i);
		same = same && a.GetRigblockId() == b.GetRigblockId() && a.GetLevel() == b.GetLevel() && a.GetRarity() == b.GetRarity() &&
			a.GetCost() == b.GetCost() && a.GetStatus() == b.GetStatus() && a.GetTimestamp() == b.GetTimestamp();
	}
	CHECK(same);
	// And the user's other nodes (creatures, squads, feed) are untouched.
	CHECK(Text(reloaded.child("user").child("creatures")) == Text(originalAgain.child("user").child("creatures")));
	CHECK(Text(reloaded.child("user").child("squads")) == Text(originalAgain.child("user").child("squads")));

	std::error_code error;
	fs::remove_all(folder, error);
}
