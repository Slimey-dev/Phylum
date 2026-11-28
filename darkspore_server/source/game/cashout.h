
#ifndef _GAME_CASHOUT_HEADER
#define _GAME_CASHOUT_HEADER

// Include
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// Game
namespace Game {
	// CashOutRoll
	// One item slot of the cash-out, as GetItemName (0x406c90), GetItemNameColor (0x4065f0) and
	// GetLootImageForPlayer (0x4069e0) read it. The client names the slot only when rigblock is an asset
	// it knows (0x9c5ff0); anything else, 0 included, shows as "undefined".
	struct CashOutRoll {
		uint32_t rigblock = 0; // +0x00, the part's rigblock asset hash; slot 0 nonzero = the player is there (0x407ec9)
		uint32_t suffix = 0; // +0x04 (read as a suffix asset by 0x9cd3d0)
		uint32_t prefix = 0; // +0x08
		uint32_t prefixSecondary = 0; // +0x0c
		uint32_t level = 0; // +0x10
		uint32_t rarity = 0; // +0x14, SporeNet::PartRarity; 0..6 only (0x43a170 names no other)
		uint32_t roll = 0; // +0x18, the roll number shown (player%dRolls)
	};

	// CashOutBlock
	// The 712 bytes after ChainCashOut 0xAB and its subtype 0 (0x449410 copies them, 0x409d60 keeps them at
	// panel+8, 0x407540 fills Chain4.swf). Every byte is written: the client reads XP, presence and the item
	// records from bytes the server used to leave as whatever memory the stream held.
	struct CashOutBlock {
		static constexpr size_t size = 0x2C8;
		static constexpr size_t players = 4;
		static constexpr size_t slots = 4;
		static constexpr size_t rollOffset = 0x90;
		static constexpr size_t rollStride = 0x24; // only the first 0x1c are read; the last record ends at 0x2c8

		uint32_t planetsCompleted = 0; // 0x00
		std::array<int32_t, players> dna {}; // 0x04, "%d" (0xcf5b90 with L"%d" at 0xfcd5d0)
		std::array<uint32_t, players> xpBefore {}; // 0x14, total XP (0x9cea00/0x9cea40)
		std::array<uint32_t, players> xpAfter {}; // 0x24; XP EARNED = after - before (0x40756c)
		std::array<uint32_t, players> goldMedals {}; // 0x34
		std::array<uint32_t, players> silverMedals {}; // 0x44
		std::array<uint32_t, players> bronzeMedals {}; // 0x54
		std::array<uint32_t, players> uniqueChances {}; // 0x64: rolls 1..100-x are "Special"
		std::array<uint32_t, players> rareChances {}; // 0x74: rolls 101-x..100 are "Purified"
		std::array<uint8_t, players> bonusGranted {}; // 0x84, cashoutBonusGranted
		std::array<std::array<CashOutRoll, slots>, players> rolls {}; // 0x90 + 0x24 * (4 * player + slot)

		std::array<uint8_t, size> Bytes() const;
	};

	// FNV-1 of the block's bytes, so a trace line and a send can be matched up.
	uint32_t CashOutDigest(const std::array<uint8_t, CashOutBlock::size>& bytes);

	// A "CASHOUT" trace line of what player `player`'s part of the block says, read back from its bytes
	// (what goes on the wire): DNA, XP before and after, medals, chances, and each item as
	// rigblock:level:rarity:roll, then the digest of the whole block.
	std::string CashOutTrace(const std::array<uint8_t, CashOutBlock::size>& bytes, size_t player);

	// The client's roll bands (0x407540, L"1-%d", L"%d-%d", L"%d-100"): 1..100-unique is a Special item,
	// 101-unique..100-rare a Rarified one, 101-rare..100 a Purified one. As a PartRarity: Special is
	// Uncommon (1), Rarified Rare (2), Purified Epic (3). INFERRED: 0x43a170 calls rarities 2 and 5
	// "Rarified" and 3 and 6 "Purified"; which of 0 and 1 is "Special" is not known.
	uint32_t RarityForRoll(uint32_t roll, uint32_t uniqueChance, uint32_t rareChance);

	// The rigblock asset hash of loot part n, "_Generated/LootRigblock<n>.LootRigblock" (as SporeNet::Part).
	uint32_t LootRigblockHash(uint32_t rigblock);

	// A cash-out item: a part with no affixes (INFERRED: the original loot rules are unknown; an affix
	// the client cannot resolve would make its name fail too). draw(lo, hi) gives a number in lo..hi.
	// Rigblocks are drawn from 2..1573: 1 and 10001 are missing from the server's asset catalog.
	template<typename Draw>
	CashOutRoll MakeCashOutRoll(Draw&& draw, uint32_t level, uint32_t uniqueChance, uint32_t rareChance) {
		CashOutRoll roll;
		roll.rigblock = LootRigblockHash(draw(2u, 1573u));
		roll.level = level < 1 ? 1 : (level > 100 ? 100 : level);
		roll.roll = draw(1u, 100u);
		roll.rarity = RarityForRoll(roll.roll, uniqueChance, rareChance);
		return roll;
	}
}

#endif
