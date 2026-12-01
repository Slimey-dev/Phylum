
// Include
#include "game/lootroll.h"
#include "sporenet/part.h"

#include <doctest/doctest.h>
#include <pugixml.hpp>

#include <string>

using namespace SporeNet;

TEST_CASE("stored rarity is the client rarity plus one") {
	CHECK(StoredRarity(0) == StoredPartRarity::Common);
	CHECK(StoredRarity(4) == StoredPartRarity::Special);
	CHECK(StoredRarity(6) == StoredPartRarity::Purified);
	CHECK(ClientRarity(StoredPartRarity::Special) == 4);
	CHECK(ClientRarity(StoredPartRarity::Invalid) == 0);
	// The three old PartRarity::Rare uses stored 2; StoredPartRarity::Uncommon is that 2.
	CHECK(static_cast<int>(StoredPartRarity::Uncommon) == 2);
}

TEST_CASE("a part from a loot roll stores its records, level and rarity") {
	Game::LootItem item;
	item.rigblock = 10302;
	item.suffix = 10218;
	item.prefix = 141;
	item.itemLevel = 16;
	item.rarity = Game::LootRarity::rarified;
	const auto part = Part::FromLoot(item, 1764374400, 30);
	CHECK(part.GetRigblockId() == 10302);
	CHECK(part.GetSuffixId() == 10218);
	CHECK(part.GetPrefixId() == 141);
	CHECK(part.GetPrefixSecondaryId() == 0);
	CHECK(part.GetLevel() == 16);
	CHECK(part.GetRarity() == StoredPartRarity::Rarified);
	CHECK(part.GetMarketStatus() == 1);
	CHECK(part.GetUsage() == 1);
	CHECK(part.GetStatus() == 0);
	CHECK(part.GetCost() == 30);
	CHECK(part.GetTimestamp() == 1764374400);
	CHECK(part.GetSuffixAssetHash() == 0x41DBC990);
	CHECK(part.GetRigblockAssetHash() != 0);

	// The API reply serves the stored rarity (the client subtracts 1) and the asset hashes.
	Parts parts;
	parts.AddPart(part);
	pugi::xml_document document;
	auto root = document.append_child("response");
	parts.WriteApi(root, false);
	const auto served = root.child("parts").child("part");
	CHECK(std::string(served.child_value("rarity")) == "6");
	CHECK(std::string(served.child_value("id")) == "1");
	CHECK(std::string(served.child_value("level")) == "16");
	CHECK(std::stoul(served.child_value("suffix_asset_id")) == part.GetSuffixAssetHash());
	CHECK(std::stoul(served.child_value("rigblock_asset_id")) == part.GetRigblockAssetHash());
}

TEST_CASE("a Special item's part is stored as rarity 5") {
	Game::LootItem item;
	item.rigblock = 2;
	item.suffix = 5;
	item.itemLevel = 11;
	item.rarity = Game::LootRarity::special;
	CHECK(Part::FromLoot(item, 0, 30).GetRarity() == StoredPartRarity::Special);
	CHECK(static_cast<int>(Part::FromLoot(item, 0, 30).GetRarity()) == 5);
}
