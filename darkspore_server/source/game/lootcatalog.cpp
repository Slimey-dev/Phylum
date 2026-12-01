
// Include
#include "lootcatalog.h"

#include "utils/dbpf.h"
#include "utils/functions.h"

#include <algorithm>
#include <cctype>

// Game
namespace Game {
	namespace {
		uint32_t U32(std::span<const uint8_t> bytes, size_t offset) {
			return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
				(static_cast<uint32_t>(bytes[offset + 2]) << 16) | (static_cast<uint32_t>(bytes[offset + 3]) << 24);
		}

		int32_t I32(std::span<const uint8_t> bytes, size_t offset) {
			return static_cast<int32_t>(U32(bytes, offset));
		}

		std::string Lower(std::string name) {
			std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return name;
		}

		// The lower-case words of 2 or more letters that end at a 0 byte, from offset on: the record's
		// list strings (parts, classes, sciences in that order).
		std::vector<std::string> RecordWords(std::span<const uint8_t> bytes, size_t offset) {
			std::vector<std::string> words;
			std::string word;
			for (size_t i = offset; i < bytes.size(); ++i) {
				const uint8_t c = bytes[i];
				if (c >= 'a' && c <= 'z') {
					word.push_back(static_cast<char>(c));
					continue;
				}
				if (c == 0 && word.size() >= 2) {
					words.push_back(word);
				}
				word.clear();
			}
			return words;
		}
	}

	uint32_t LootSlotBit(std::string name) {
		name = Lower(std::move(name));
		if (name == "defense") return LootSlot::defense;
		if (name == "offense") return LootSlot::offense;
		if (name == "utility") return LootSlot::utility;
		if (name == "grasper" || name == "hand" || name == "hands") return LootSlot::hand;
		if (name == "foot" || name == "feet") return LootSlot::foot;
		if (name == "weapon") return LootSlot::weapon;
		return 0;
	}

	uint32_t LootClassBit(std::string name) {
		name = Lower(std::move(name));
		if (name == "sentinel") return LootClass::sentinel;
		if (name == "ravager") return LootClass::ravager;
		if (name == "tempest") return LootClass::tempest;
		return 0;
	}

	uint32_t LootScienceBit(std::string name) {
		name = Lower(std::move(name));
		if (name == "cyber" || name == "tech") return LootScience::cyber;
		if (name == "chrono" || name == "quantum") return LootScience::chrono;
		if (name == "bio" || name == "life") return LootScience::bio;
		if (name == "plasma") return LootScience::plasma;
		if (name == "necro") return LootScience::necro;
		return 0;
	}

	uint32_t LootAssetHash(LootAssetKind kind, uint32_t id) {
		if (id == 0) {
			return 0;
		}
		const char* type = "LootRigblock";
		switch (kind) {
			case LootAssetKind::Rigblock: type = "LootRigblock"; break;
			case LootAssetKind::Suffix: type = "LootSuffix"; break;
			case LootAssetKind::Prefix: type = "LootPrefix"; break;
		}
		const std::string name = std::string("_Generated/") + type + std::to_string(id) + "." + type;
		return utils::hash_id(name);
	}

	bool LootCatalog::DecodeRigblock(std::span<const uint8_t> bytes, LootRigblockRecord& record) {
		if (bytes.size() < 0x78) {
			return false;
		}
		record.id = U32(bytes, 0x00);
		record.minLevel = I32(bytes, 0x40);
		record.maxLevel = I32(bytes, 0x44);
		record.isUnique = bytes[0x68] != 0;
		record.partMask = U32(bytes, 0x6c);
		record.classMask = U32(bytes, 0x70);
		record.sciMask = U32(bytes, 0x74);
		return true;
	}

	bool LootCatalog::DecodeSuffix(std::span<const uint8_t> bytes, LootSuffixRecord& record) {
		if (bytes.size() < 0x244) {
			return false;
		}
		record.id = U32(bytes, 0x00);
		record.minLevel = I32(bytes, 0x14);
		record.maxLevel = I32(bytes, 0x18);
		record.isUnique = bytes[0x34] != 0;
		record.isBasic = bytes[0x35] != 0;
		record.partMask = U32(bytes, 0x238);
		record.classMask = U32(bytes, 0x23c);
		record.sciMask = U32(bytes, 0x240);
		return true;
	}

	bool LootCatalog::DecodePrefix(std::span<const uint8_t> bytes, LootPrefixRecord& record) {
		if (bytes.size() < 0x230) {
			return false;
		}
		record.id = U32(bytes, 0x00);
		record.minLevel = I32(bytes, 0x1c);
		record.maxLevel = I32(bytes, 0x20);
		record.partMask = U32(bytes, 0x224);
		record.classMask = U32(bytes, 0x228);
		record.sciMask = U32(bytes, 0x22c);

		// The list strings, only to cross-check the masks: part names, then class names, then science
		// names, as many as the counts at +0x08, +0x10 and +0x18 say.
		const uint32_t parts = U32(bytes, 0x08);
		const uint32_t classes = U32(bytes, 0x10);
		const uint32_t sciences = U32(bytes, 0x18);
		const auto words = RecordWords(bytes, 0x230);
		record.partMaskFromStrings = 0;
		record.classMaskFromStrings = 0;
		record.sciMaskFromStrings = 0;
		for (size_t i = 0; i < words.size(); ++i) {
			if (i < parts) {
				record.partMaskFromStrings |= LootSlotBit(words[i]);
			} else if (i < static_cast<size_t>(parts) + classes) {
				record.classMaskFromStrings |= LootClassBit(words[i]);
			} else if (i < static_cast<size_t>(parts) + classes + sciences) {
				record.sciMaskFromStrings |= LootScienceBit(words[i]);
			}
		}
		return true;
	}

	LootCatalog LootCatalog::FromPackage(const utils::DbpfPackage& package) {
		LootCatalog catalog;
		for (const auto& entry : package.Entries()) {
			if (entry.type != LootRecordType::rigblock && entry.type != LootRecordType::suffix && entry.type != LootRecordType::prefix) {
				continue;
			}
			std::vector<uint8_t> bytes;
			try {
				bytes = package.Read(entry);
			} catch (const utils::DbpfError&) {
				++catalog.mSkipped;
				continue;
			}
			bool decoded = false;
			if (entry.type == LootRecordType::rigblock) {
				LootRigblockRecord record;
				if ((decoded = DecodeRigblock(bytes, record))) {
					catalog.Add(record);
				}
			} else if (entry.type == LootRecordType::suffix) {
				LootSuffixRecord record;
				if ((decoded = DecodeSuffix(bytes, record))) {
					catalog.Add(record);
				}
			} else {
				LootPrefixRecord record;
				if ((decoded = DecodePrefix(bytes, record))) {
					catalog.Add(record);
				}
			}
			if (!decoded) {
				++catalog.mSkipped;
			}
		}
		// The package's order is its own; sorted by id, the catalog's order does not depend on it.
		std::sort(catalog.mRigblocks.begin(), catalog.mRigblocks.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
		std::sort(catalog.mSuffixes.begin(), catalog.mSuffixes.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
		std::sort(catalog.mPrefixes.begin(), catalog.mPrefixes.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
		catalog.mRigblockIndex.clear();
		catalog.mSuffixIndex.clear();
		catalog.mPrefixIndex.clear();
		for (size_t i = 0; i < catalog.mRigblocks.size(); ++i) catalog.mRigblockIndex[catalog.mRigblocks[i].id] = i;
		for (size_t i = 0; i < catalog.mSuffixes.size(); ++i) catalog.mSuffixIndex[catalog.mSuffixes[i].id] = i;
		for (size_t i = 0; i < catalog.mPrefixes.size(); ++i) catalog.mPrefixIndex[catalog.mPrefixes[i].id] = i;
		return catalog;
	}

	void LootCatalog::Add(const LootRigblockRecord& record) {
		mRigblockIndex[record.id] = mRigblocks.size();
		mRigblocks.push_back(record);
	}

	void LootCatalog::Add(const LootSuffixRecord& record) {
		mSuffixIndex[record.id] = mSuffixes.size();
		mSuffixes.push_back(record);
	}

	void LootCatalog::Add(const LootPrefixRecord& record) {
		mPrefixIndex[record.id] = mPrefixes.size();
		mPrefixes.push_back(record);
	}

	const LootRigblockRecord* LootCatalog::FindRigblock(uint32_t id) const {
		const auto it = mRigblockIndex.find(id);
		return it == mRigblockIndex.end() ? nullptr : &mRigblocks[it->second];
	}

	const LootSuffixRecord* LootCatalog::FindSuffix(uint32_t id) const {
		const auto it = mSuffixIndex.find(id);
		return it == mSuffixIndex.end() ? nullptr : &mSuffixes[it->second];
	}

	const LootPrefixRecord* LootCatalog::FindPrefix(uint32_t id) const {
		const auto it = mPrefixIndex.find(id);
		return it == mPrefixIndex.end() ? nullptr : &mPrefixes[it->second];
	}
}
