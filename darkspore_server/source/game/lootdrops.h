
#ifndef _GAME_LOOTDROPS_HEADER
#define _GAME_LOOTDROPS_HEADER

// Include
#include "lootroll.h"

#include <cstdint>
#include <optional>

// Game
namespace Game {
	// What a death's DNA depends on about its victim.
	struct DnaVictim {
		bool hero = false; // a player's hero
		bool pet = false; // a hero's summon (its class IsPet)
		bool playersTeam = false; // team 1
		uint32_t dropTypes = 0xFFFFFFFFu; // the class's dropType bits; an empty list counts as all (as for orbs, INFERRED)
		bool cantDropLoot = false; // marked by nGameObject.MarkCantDropLoot (0x9ce8d0 then drops nothing)
	};

	// Whether a death can drop DNA at all: not a hero, not a pet, not on the players' team, not marked by
	// MarkCantDropLoot, and its class drops DNA (DropType::DNA, bit 16).
	bool DnaDropEligible(const DnaVictim& victim);

	// DnaDropRule
	// 0x9cabf0, the DNA a death drops: nothing below difficulty 1; a 25 % chance (Unit() <= 0.25); then
	// max(1, round((1 / 0.25) * value * 0.1 * growth(L) * r * (1 + DNADropped))), with L = sub + 10 * tier
	// (0x9bcc70) and r uniform in 0.5..1.5 (0x9bcef0). growth is 1.03^L up to 70, then 1.02 per level to
	// 130, then 1.01 per level. value is the victim's challengeValue (+30 for an Elite, 0x9ce140).
	namespace DnaDropRule {
		constexpr float chance = 0.25f;
		constexpr float valueScale = 0.1f;
		double Growth(uint32_t effectiveLevel);
		std::optional<int32_t> Roll(uint32_t difficulty, int32_t value, float dnaDropped, LootRandom& random);
		// The amount for a given r, without the chance draw (tests and checks).
		int32_t Amount(uint32_t difficulty, int32_t value, float dnaDropped, float r);
	}

	// The challenge value an Elite adds to a death's drop (0x9ce140, before the DNA and loot branches).
	constexpr int32_t eliteDropBonus = 30;

	// DeathDropRule
	// 0x9ce140's loot branch (LOOT_DROPS): chance = players * value * 0.45 * 0.01, times (1 + LootFind)
	// for a killer with combatant data; then by the victim's NpcType: Minion, Special and Agent (0, 1, 5)
	// one draw; Boss (2) Below(2n + 1) + 3n draws; Interactable and Captain (4, 7) n draws, n the players;
	// Destructible and Victim (3, 6) none. A draw passes when Unit() < chance, and each passing one rolls
	// an in-level item (0x9cdf40).
	namespace DeathDropRule {
		constexpr float lootScale = 0.45f;
		float LootChance(uint32_t players, int32_t value, float lootFind);
		// How many draws a death makes (Below drawn for a boss).
		uint32_t DrawCount(uint32_t npcType, uint32_t players, LootRandom& random);
		// How many of them pass.
		uint32_t LootDrops(uint32_t npcType, uint32_t players, int32_t value, float lootFind, LootRandom& random);
	}

	// 0x9c98c0: the container noun of an in-level item by its rarity (Common white, Uncommon green, Rare
	// Loot_Drop, Epic purple); nullptr for a unique rarity, which never drops in a level.
	const char* LootNounForRarity(uint32_t rarity);

	// The in-level item roll (0x9cdf40): nothing below difficulty 1, else RollLoot not unique with the
	// tier's npcDropRarityChances (pU, pR, pE), no bonus. INFERRED: planets 1.
	std::optional<LootItem> RollInLevelItem(uint32_t difficulty, const LootPreferences& prefs, const LootCatalog& catalog, LootRandom& random);
}

#endif
