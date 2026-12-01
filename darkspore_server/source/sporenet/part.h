
#ifndef _SPORENET_PART_HEADER
#define _SPORENET_PART_HEADER

// Include
#include <cstdint>
#include <string_view>
#include <vector>
#include <pugixml.hpp>
#include "utils/json.h"

namespace Game {
	struct LootItem;
}

// SporeNet
namespace SporeNet {
	// PartUsage
	enum class PartUsage : uint8_t {

	};

	// StoredPartRarity
	// A part's rarity as the account stores it and the web API serves it: the client rarity + 1 (the
	// client's part parser 0x4acc60 subtracts 1). The names are the client's for the stored values:
	// stored 1 is a Common part, 5 a Special (unique) one. Renamed from PartRarity, whose names were one
	// off (its Rare was stored 2, a client Uncommon), so that no old use compiles unchanged.
	enum class StoredPartRarity : uint8_t {
		Invalid = 0,
		Common = 1,
		Uncommon = 2,
		Rare = 3,
		Epic = 4,
		Special = 5,
		Rarified = 6,
		Purified = 7
	};

	// Client rarity (0..6, game/lootroll.h LootRarity) to stored, and back (stored 0 gives 0).
	StoredPartRarity StoredRarity(uint32_t clientRarity);
	uint32_t ClientRarity(StoredPartRarity stored);

	// Part
	class Part {
		public:
			static std::string_view GetName(uint16_t id);

			Part(uint32_t rigblock);
			Part(const pugi::xml_node& node);
			Part(rapidjson::Value& object);

			// A part earned from a loot roll: its records, level and rarity (stored = client + 1); INFERRED
			// for the rest: market_status 1 (owned), usage 1, status 0, not flair, on no creature, created
			// now, and the given cost (LootPreferences itemCost).
			static Part FromLoot(const Game::LootItem& item, uint64_t nowSeconds, uint32_t cost);

			bool Read(const pugi::xml_node& node);
			void Write(pugi::xml_node& node) const;
			void WriteApi(pugi::xml_node& node, uint32_t index, bool offer) const;

			bool Read(rapidjson::Value& object);
			rapidjson::Value Write(rapidjson::Document::AllocatorType& allocator, uint32_t index, bool api = false) const;

			std::string_view GetName() const;

			uint64_t GetTimestamp() const;

			uint32_t GetRigblockAssetHash() const;
			uint32_t GetPrefixAssetHash() const;
			uint32_t GetPrefixSecondaryAssetHash() const;
			uint32_t GetSuffixAssetHash() const;

			uint16_t GetLevel() const;
			uint32_t GetCost() const { return mCost; }
			uint8_t GetMarketStatus() const { return mMarketStatus; }
			uint8_t GetStatus() const { return mStatus; }
			uint8_t GetUsage() const { return mUsage; }
			bool IsFlair() const { return mIsFlair; }
			uint32_t GetEquippedToCreatureId() const { return mEquippedToCreatureId; }
			uint16_t GetRigblockId() const { return mRigblockAssetId; }
			uint16_t GetSuffixId() const { return mSuffixAssetId; }
			uint16_t GetPrefixId() const { return mPrefixAssetId; }
			uint16_t GetPrefixSecondaryId() const { return mPrefixSecondaryAssetId; }
			StoredPartRarity GetRarity() const;

			void SetRigblock(uint16_t rigblock);
			void SetPrefix(uint16_t prefix, bool secondary = false);
			void SetSuffix(uint16_t suffix);

			void SetCreationDate(uint64_t timestamp);
			void SetCost(uint32_t cost);
			void SetLevel(uint16_t level);
			void SetRarity(StoredPartRarity rarity);
			void SetMarketStatus(uint8_t marketStatus);
			void SetStatus(uint8_t status);
			void SetUsage(uint8_t usage);
			void SetIsFlair(bool flair);

		private:
			uint64_t mTimestamp = 0;

			uint32_t mRigblockAssetHash = 0;
			uint32_t mPrefixAssetHash = 0;
			uint32_t mPrefixSecondaryAssetHash = 0;
			uint32_t mSuffixAssetHash = 0;
			uint32_t mCost = 0;
			uint32_t mEquippedToCreatureId = 0;

			uint16_t mRigblockAssetId = 0;
			uint16_t mPrefixAssetId = 0;
			uint16_t mPrefixSecondaryAssetId = 0;
			uint16_t mSuffixAssetId = 0;
			uint16_t mLevel = 0;

			StoredPartRarity mRarity = StoredPartRarity::Invalid;
			uint8_t mMarketStatus = 0;
			uint8_t mStatus = 0;
			uint8_t mUsage = 0;

			bool mIsFlair = false;

			friend class Parts;
	};

	// Parts
	class Parts {
		public:
			decltype(auto) begin() { return mItems.begin(); }
			decltype(auto) begin() const { return mItems.begin(); }
			decltype(auto) end() { return mItems.end(); }
			decltype(auto) end() const { return mItems.end(); }

			auto& data() { return mItems; }
			const auto& data() const { return mItems; }

			size_t size() const { return mItems.size(); }
			bool empty() const { return mItems.empty(); }

			Part& GetPart(size_t index);
			const Part& GetPart(size_t index) const;

			void AddPart(Part part);

			// api.inventory.updatePartStatus: part ids are the 1-based positions getPartList serves (WriteApi).
			// An id of 0 or past the end is skipped. Gives how many parts were set.
			size_t SetStatuses(const std::vector<uint32_t>& ids, const std::vector<uint8_t>& statuses);

			void Read(const pugi::xml_node& node);
			void Write(pugi::xml_node& node) const;
			void WriteApi(pugi::xml_node& node, bool offer) const;

		private:
			std::vector<Part> mItems;
	};
}

#endif
