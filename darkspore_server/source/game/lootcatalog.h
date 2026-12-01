
#ifndef _GAME_LOOTCATALOG_HEADER
#define _GAME_LOOTCATALOG_HEADER

// Include
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace utils {
	class DbpfPackage;
}

// Game
namespace Game {
	// Loot slot bits (the rigblock's part enum and the masks of suffixes and prefixes), as the
	// lootrigblock XML's part types and the client records agree: defense 1, offense 2, utility 4,
	// grasper (hand) 16, foot 32, weapon 64.
	namespace LootSlot {
		constexpr uint32_t defense = 1;
		constexpr uint32_t offense = 2;
		constexpr uint32_t utility = 4;
		constexpr uint32_t hand = 16;
		constexpr uint32_t foot = 32;
		constexpr uint32_t weapon = 64;
	}

	// Science bits: cyber (tech) 1, chrono (quantum) 2, bio 4, plasma 8, necro 16.
	namespace LootScience {
		constexpr uint32_t cyber = 1;
		constexpr uint32_t chrono = 2;
		constexpr uint32_t bio = 4;
		constexpr uint32_t plasma = 8;
		constexpr uint32_t necro = 16;
		constexpr uint32_t all = 0xffffffff;
	}

	// Class bits: sentinel 1, ravager 2, tempest 4.
	namespace LootClass {
		constexpr uint32_t sentinel = 1;
		constexpr uint32_t ravager = 2;
		constexpr uint32_t tempest = 4;
	}

	// One LootRigblock record (type 0x1bced3d7) as the client's filter 0x9cce60 reads it: id +0x00,
	// level range +0x40/+0x44, isUnique (byte) +0x68, part bit +0x6c, class mask +0x70, science +0x74.
	struct LootRigblockRecord {
		uint32_t id = 0;
		bool isUnique = false;
		uint32_t partMask = 0;
		uint32_t classMask = 0;
		uint32_t sciMask = 0;
		int32_t minLevel = 0;
		int32_t maxLevel = 0;
	};

	// One LootSuffix record (type 0x447dc2e5) as 0x9ccf80 reads it: id +0x00, level range +0x14/+0x18,
	// isUnique +0x34, isBasic +0x35, part/class/science masks +0x238/+0x23c/+0x240.
	struct LootSuffixRecord {
		uint32_t id = 0;
		bool isUnique = false;
		bool isBasic = false;
		uint32_t partMask = 0;
		uint32_t classMask = 0;
		uint32_t sciMask = 0;
		int32_t minLevel = 0;
		int32_t maxLevel = 0;
	};

	// One LootPrefix record (type 0x6a1812c6) as 0x9cd0d0 reads it: id +0x00, the list counts at +0x08
	// (parts), +0x10 (classes), +0x18 (sciences), level range +0x1c/+0x20, part/class/science masks
	// +0x224/+0x228/+0x22c; the list strings from +0x230 (only used to cross-check the masks).
	struct LootPrefixRecord {
		uint32_t id = 0;
		uint32_t partMask = 0;
		uint32_t classMask = 0;
		uint32_t sciMask = 0;
		int32_t minLevel = 0;
		int32_t maxLevel = 0;
		// The masks rebuilt from the record's own list strings (cross-check).
		uint32_t partMaskFromStrings = 0;
		uint32_t classMaskFromStrings = 0;
		uint32_t sciMaskFromStrings = 0;
	};

	namespace LootRecordType {
		constexpr uint32_t rigblock = 0x1bced3d7;
		constexpr uint32_t suffix = 0x447dc2e5;
		constexpr uint32_t prefix = 0x6a1812c6;
	}

	enum class LootAssetKind { Rigblock, Suffix, Prefix };

	// The asset hash the cash-out block and the web API name a loot record by: FNV-1 of the lower-cased
	// "_Generated/LootRigblock<n>.LootRigblock" (LootSuffix, LootPrefix the same way). Proven for
	// rigblocks (the API's parts and base4's cash-out); for suffixes and prefixes see docs/loot.md (the
	// roll stores the value at +0x5c of each asset handle). 0 for id 0 (no affix).
	uint32_t LootAssetHash(LootAssetKind kind, uint32_t id);

	// LootCatalog
	// The client's loot records, decoded from AssetData_Binary.package.
	class LootCatalog {
		public:
			// Decoders; false (and nothing added) for a record shorter than its last field.
			static bool DecodeRigblock(std::span<const uint8_t> bytes, LootRigblockRecord& record);
			static bool DecodeSuffix(std::span<const uint8_t> bytes, LootSuffixRecord& record);
			static bool DecodePrefix(std::span<const uint8_t> bytes, LootPrefixRecord& record);

			// Every record of the three types in the package. Entries that fail to read or decode are
			// skipped and counted in Skipped().
			static LootCatalog FromPackage(const utils::DbpfPackage& package);

			void Add(const LootRigblockRecord& record);
			void Add(const LootSuffixRecord& record);
			void Add(const LootPrefixRecord& record);

			const std::vector<LootRigblockRecord>& Rigblocks() const { return mRigblocks; }
			const std::vector<LootSuffixRecord>& Suffixes() const { return mSuffixes; }
			const std::vector<LootPrefixRecord>& Prefixes() const { return mPrefixes; }

			const LootRigblockRecord* FindRigblock(uint32_t id) const;
			const LootSuffixRecord* FindSuffix(uint32_t id) const;
			const LootPrefixRecord* FindPrefix(uint32_t id) const;

			size_t Skipped() const { return mSkipped; }
			bool Empty() const { return mRigblocks.empty() || mSuffixes.empty(); }

		private:
			std::vector<LootRigblockRecord> mRigblocks;
			std::vector<LootSuffixRecord> mSuffixes;
			std::vector<LootPrefixRecord> mPrefixes;
			std::unordered_map<uint32_t, size_t> mRigblockIndex;
			std::unordered_map<uint32_t, size_t> mSuffixIndex;
			std::unordered_map<uint32_t, size_t> mPrefixIndex;
			size_t mSkipped = 0;
	};

	// The bit of a slot, class or science name as the loot XML and record strings spell them
	// ("Defense", "grasper", "tech"...); 0 for a name it does not know.
	uint32_t LootSlotBit(std::string name);
	uint32_t LootClassBit(std::string name);
	uint32_t LootScienceBit(std::string name);
}

#endif
