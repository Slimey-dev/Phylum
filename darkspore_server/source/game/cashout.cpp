
// Include
#include "cashout.h"

#include "utils/functions.h"

#include <algorithm>
#include <format>
#include <string>

// Game
namespace Game {
	namespace {
		void Put(std::array<uint8_t, CashOutBlock::size>& bytes, size_t offset, uint32_t value) {
			bytes[offset + 0] = static_cast<uint8_t>(value);
			bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
			bytes[offset + 2] = static_cast<uint8_t>(value >> 16);
			bytes[offset + 3] = static_cast<uint8_t>(value >> 24);
		}

		template<typename T>
		void PutArray(std::array<uint8_t, CashOutBlock::size>& bytes, size_t offset, const std::array<T, CashOutBlock::players>& values) {
			for (size_t i = 0; i < values.size(); ++i) {
				Put(bytes, offset + 4 * i, static_cast<uint32_t>(values[i]));
			}
		}
	}

	std::array<uint8_t, CashOutBlock::size> CashOutBlock::Bytes() const {
		std::array<uint8_t, size> bytes {};
		Put(bytes, 0x00, planetsCompleted);
		PutArray(bytes, 0x04, dna);
		PutArray(bytes, 0x14, xpBefore);
		PutArray(bytes, 0x24, xpAfter);
		PutArray(bytes, 0x34, goldMedals);
		PutArray(bytes, 0x44, silverMedals);
		PutArray(bytes, 0x54, bronzeMedals);
		PutArray(bytes, 0x64, uniqueChances);
		PutArray(bytes, 0x74, rareChances);
		for (size_t i = 0; i < players; ++i) {
			bytes[0x84 + i] = bonusGranted[i];
		}
		for (size_t player = 0; player < players; ++player) {
			for (size_t slot = 0; slot < slots; ++slot) {
				const auto& roll = rolls[player][slot];
				const size_t offset = rollOffset + rollStride * (slots * player + slot);
				Put(bytes, offset + 0x00, roll.rigblock);
				Put(bytes, offset + 0x04, roll.suffix);
				Put(bytes, offset + 0x08, roll.prefix);
				Put(bytes, offset + 0x0c, roll.prefixSecondary);
				Put(bytes, offset + 0x10, roll.level);
				Put(bytes, offset + 0x14, roll.rarity);
				Put(bytes, offset + 0x18, roll.roll);
			}
		}
		return bytes;
	}

	uint32_t CashOutDigest(const std::array<uint8_t, CashOutBlock::size>& bytes) {
		uint32_t hash = 0x811C9DC5;
		for (const auto byte : bytes) {
			hash *= 0x01000193;
			hash ^= byte;
		}
		return hash;
	}

	std::string CashOutTrace(const std::array<uint8_t, CashOutBlock::size>& bytes, size_t player) {
		const auto get = [&bytes](size_t offset) {
			return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
				(static_cast<uint32_t>(bytes[offset + 2]) << 16) | (static_cast<uint32_t>(bytes[offset + 3]) << 24);
		};
		if (player >= CashOutBlock::players) {
			return std::format("CASHOUT skip player={}", player);
		}

		const size_t p = 4 * player;
		std::string line = std::format("CASHOUT player={} planets={} dna={} xpBefore={} xpAfter={} medals={}/{}/{} chances={}/{} bonus={} items=",
			player, get(0x00), static_cast<int32_t>(get(0x04 + p)), get(0x14 + p), get(0x24 + p),
			get(0x34 + p), get(0x44 + p), get(0x54 + p), get(0x64 + p), get(0x74 + p), bytes[0x84 + player]);
		for (size_t slot = 0; slot < CashOutBlock::slots; ++slot) {
			const size_t offset = CashOutBlock::rollOffset + CashOutBlock::rollStride * (CashOutBlock::slots * player + slot);
			line += std::format("{}{}:{}:{}:{}", slot ? "," : "", get(offset), get(offset + 0x10), get(offset + 0x14), get(offset + 0x18));
		}
		line += std::format(" digest={:#010x}", CashOutDigest(bytes));
		return line;
	}

	uint32_t RarityForRoll(uint32_t roll, uint32_t uniqueChance, uint32_t rareChance) {
		constexpr uint32_t special = 1; // PartRarity::Uncommon (INFERRED)
		constexpr uint32_t rarified = 2; // PartRarity::Rare
		constexpr uint32_t purified = 3; // PartRarity::Epic
		const auto edge = [](uint32_t chance) { return 100 - std::min<uint32_t>(chance, 100); };
		if (roll <= edge(uniqueChance)) {
			return special;
		}
		if (roll <= edge(rareChance)) {
			return rarified;
		}
		return purified;
	}

	uint32_t LootRigblockHash(uint32_t rigblock) {
		const std::string name = "_Generated/LootRigblock" + std::to_string(rigblock) + ".LootRigblock";
		return utils::hash_id(name);
	}
}
