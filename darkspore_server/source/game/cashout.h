
#ifndef _GAME_CASHOUT_HEADER
#define _GAME_CASHOUT_HEADER

// Include
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// Game
namespace Game {
	struct LootItem;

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
		uint32_t rarity = 0; // +0x14, the client rarity 0..6 (0x43a170 names no other); cash-out items are 4..6
		uint32_t roll = 0; // +0x18, the roll number shown (player%dRolls)

		// A rolled item as the block names it: the records' asset hashes (LootAssetHash: the full-path FNV,
		// which is what asset handle +0x5c holds, 0x9c83a0; 0x9c5ff0 looks assets up by it), 0 for no affix.
		static CashOutRoll FromLootItem(const LootItem& item);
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
		// 0x64 and 0x74 are the two chances of the client's unique roll (0x407540's bands, 0x9cd990 with
		// unique = 1): rolls 1..100-a are Special, 101-a..100-b Rarified, 101-b..100 Purified. a is
		// nLootRules[1]'s chance, b its epicChance.
		std::array<uint32_t, players> rarifiedChance64 {}; // 0x64
		std::array<uint32_t, players> purifiedChance74 {}; // 0x74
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

	// The client's roll bands (0x407540, L"1-%d", L"%d-%d", L"%d-100"): 1..100-a is a Special item (4),
	// 101-a..100-b a Rarified one (5), 101-b..100 a Purified one (6), with a = block 0x64 and b = 0x74.
	uint32_t CashOutRarityForRoll(uint32_t roll, uint32_t rarifiedChance, uint32_t purifiedChance);

	// The old placeholder's bands (LOOT_REWARDS off): the same edges, but rarities 1..3. Kept so that the
	// switch gives today's bytes.
	uint32_t PlaceholderRarityForRoll(uint32_t roll, uint32_t uniqueChance, uint32_t rareChance);

	// The rigblock asset hash of loot part n, "_Generated/LootRigblock<n>.LootRigblock" (as SporeNet::Part).
	uint32_t LootRigblockHash(uint32_t rigblock);

	// The old placeholder item (LOOT_REWARDS off): a part with no affixes. draw(lo, hi) gives a number
	// in lo..hi. Rigblocks are drawn from 2..1573: 1 and 10001 are missing from the server's asset catalog.
	template<typename Draw>
	CashOutRoll MakeCashOutRoll(Draw&& draw, uint32_t level, uint32_t uniqueChance, uint32_t rareChance) {
		CashOutRoll roll;
		roll.rigblock = LootRigblockHash(draw(2u, 1573u));
		roll.level = level < 1 ? 1 : (level > 100 ? 100 : level);
		roll.roll = draw(1u, 100u);
		roll.rarity = PlaceholderRarityForRoll(roll.roll, uniqueChance, rareChance);
		return roll;
	}
}

#endif
