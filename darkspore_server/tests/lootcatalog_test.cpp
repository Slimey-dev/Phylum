
// Include
#include "game/lootcatalog.h"

#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <vector>

using namespace Game;

namespace {
	void Put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
		for (int i = 0; i < 4; ++i) {
			bytes[offset + i] = static_cast<uint8_t>(value >> (8 * i));
		}
	}

	void PutString(std::vector<uint8_t>& bytes, size_t& offset, const char* text) {
		std::memcpy(bytes.data() + offset, text, std::strlen(text) + 1);
		offset += std::strlen(text) + 1 + 3; // some padding between the strings, as in the records
	}
}

TEST_CASE("a rigblock record's fields come from the client's offsets") {
	std::vector<uint8_t> bytes(0x167, 0);
	Put32(bytes, 0x00, 1285);
	Put32(bytes, 0x40, 6);
	Put32(bytes, 0x44, 1000);
	bytes[0x68] = 1;
	Put32(bytes, 0x6c, LootSlot::defense);
	Put32(bytes, 0x70, 7);
	Put32(bytes, 0x74, 31);
	LootRigblockRecord record;
	REQUIRE(LootCatalog::DecodeRigblock(bytes, record));
	CHECK(record.id == 1285);
	CHECK(record.minLevel == 6);
	CHECK(record.maxLevel == 1000);
	CHECK(record.isUnique);
	CHECK(record.partMask == 1);
	CHECK(record.classMask == 7);
	CHECK(record.sciMask == 31);
}

TEST_CASE("a suffix record's flags and masks come from the client's offsets") {
	std::vector<uint8_t> bytes(0x2c8, 0);
	Put32(bytes, 0x00, 10218);
	Put32(bytes, 0x14, 31);
	Put32(bytes, 0x18, 1000);
	bytes[0x34] = 1;
	bytes[0x35] = 0;
	Put32(bytes, 0x238, LootSlot::offense);
	Put32(bytes, 0x23c, LootClass::tempest);
	Put32(bytes, 0x240, LootScience::necro);
	LootSuffixRecord record;
	REQUIRE(LootCatalog::DecodeSuffix(bytes, record));
	CHECK(record.id == 10218);
	CHECK(record.minLevel == 31);
	CHECK(record.isUnique);
	CHECK_FALSE(record.isBasic);
	CHECK(record.partMask == 2);
	CHECK(record.classMask == 4);
	CHECK(record.sciMask == 16);

	bytes[0x34] = 0;
	bytes[0x35] = 1;
	REQUIRE(LootCatalog::DecodeSuffix(bytes, record));
	CHECK_FALSE(record.isUnique);
	CHECK(record.isBasic);
}

TEST_CASE("a prefix record's three mask words are all read, and its strings cross-check them") {
	std::vector<uint8_t> bytes(0x293, 0);
	Put32(bytes, 0x00, 141);
	Put32(bytes, 0x08, 1); // one part
	Put32(bytes, 0x10, 3); // three classes
	Put32(bytes, 0x18, 1); // one science
	Put32(bytes, 0x1c, 1);
	Put32(bytes, 0x20, 1000);
	Put32(bytes, 0x224, LootSlot::offense);
	Put32(bytes, 0x228, 7);
	Put32(bytes, 0x22c, LootScience::chrono);
	size_t at = 0x230;
	PutString(bytes, at, "offense");
	PutString(bytes, at, "tempest");
	PutString(bytes, at, "sentinel");
	PutString(bytes, at, "ravager");
	PutString(bytes, at, "chrono");
	LootPrefixRecord record;
	REQUIRE(LootCatalog::DecodePrefix(bytes, record));
	CHECK(record.id == 141);
	CHECK(record.minLevel == 1);
	CHECK(record.maxLevel == 1000);
	CHECK(record.partMask == 2);
	CHECK(record.classMask == 7);
	CHECK(record.sciMask == 2);
	CHECK(record.partMaskFromStrings == record.partMask);
	CHECK(record.classMaskFromStrings == record.classMask);
	CHECK(record.sciMaskFromStrings == record.sciMask);
}

TEST_CASE("records shorter than their last field are not decoded") {
	std::vector<uint8_t> shortRig(0x77, 0);
	LootRigblockRecord rig;
	CHECK_FALSE(LootCatalog::DecodeRigblock(shortRig, rig));
	std::vector<uint8_t> shortSuffix(0x243, 0);
	LootSuffixRecord suffix;
	CHECK_FALSE(LootCatalog::DecodeSuffix(shortSuffix, suffix));
	std::vector<uint8_t> shortPrefix(0x22f, 0);
	LootPrefixRecord prefix;
	CHECK_FALSE(LootCatalog::DecodePrefix(shortPrefix, prefix));
}

TEST_CASE("loot asset hashes are FNV-1 of the lower-cased generated paths") {
	CHECK(LootAssetHash(LootAssetKind::Rigblock, 2) == 0x477AC0C2);
	CHECK(LootAssetHash(LootAssetKind::Prefix, 140) == 0x2ACFDDBB);
	CHECK(LootAssetHash(LootAssetKind::Suffix, 10218) == 0x41DBC990);
	CHECK(LootAssetHash(LootAssetKind::Suffix, 0) == 0);
}

TEST_CASE("the catalog finds records by id") {
	LootCatalog catalog;
	LootRigblockRecord rig;
	rig.id = 5;
	catalog.Add(rig);
	LootSuffixRecord suffix;
	suffix.id = 7;
	catalog.Add(suffix);
	CHECK(catalog.FindRigblock(5) != nullptr);
	CHECK(catalog.FindRigblock(6) == nullptr);
	CHECK(catalog.FindSuffix(7) != nullptr);
	CHECK(catalog.FindPrefix(7) == nullptr);
	CHECK_FALSE(catalog.Empty());
}

TEST_CASE("slot, class and science names map to the records' bits") {
	CHECK(LootSlotBit("Defense") == 1);
	CHECK(LootSlotBit("grasper") == 16);
	CHECK(LootSlotBit("Foot") == 32);
	CHECK(LootSlotBit("Weapon") == 64);
	CHECK(LootClassBit("ravager") == 2);
	CHECK(LootScienceBit("tech") == 1);
	CHECK(LootScienceBit("necro") == 16);
	CHECK(LootScienceBit("nse") == 0);
}
