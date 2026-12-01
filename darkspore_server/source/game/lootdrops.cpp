
// Include
#include "lootdrops.h"

#include <algorithm>
#include <cmath>

// Game
namespace Game {
	bool DnaDropEligible(const DnaVictim& victim) {
		constexpr uint32_t dnaBit = 1u << 4; // DropType::DNA
		return !victim.hero && !victim.pet && !victim.playersTeam && !victim.cantDropLoot && (victim.dropTypes & dnaBit) != 0;
	}

	double DnaDropRule::Growth(uint32_t effectiveLevel) {
		const double level = effectiveLevel;
		if (effectiveLevel < 71) {
			return std::pow(1.03, level);
		}
		if (effectiveLevel < 131) {
			return std::pow(1.03, 70.0) * std::pow(1.02, level - 70.0);
		}
		return std::pow(1.03, 70.0) * std::pow(1.02, 60.0) * std::pow(1.01, level - 130.0);
	}

	int32_t DnaDropRule::Amount(uint32_t difficulty, int32_t value, float dnaDropped, float r) {
		const auto split = DifficultySplit::Of(difficulty);
		const uint32_t effectiveLevel = split.sub + 10 * split.tier;
		const double amount = (1.0 / chance) * value * valueScale * Growth(effectiveLevel) * r;
		const auto rounded = static_cast<int32_t>(std::lround(amount * (1.0 + dnaDropped)));
		return std::max(rounded, 1);
	}

	std::optional<int32_t> DnaDropRule::Roll(uint32_t difficulty, int32_t value, float dnaDropped, LootRandom& random) {
		if (difficulty < 1) {
			return std::nullopt;
		}
		if (random.Unit() > chance) {
			return std::nullopt;
		}
		// 0x9bcef0(0.5, 1.5): INFERRED as lo + (hi - lo) * Unit().
		const float r = 0.5f + random.Unit();
		return Amount(difficulty, value, dnaDropped, r);
	}

	float DeathDropRule::LootChance(uint32_t players, int32_t value, float lootFind) {
		return static_cast<float>(players) * static_cast<float>(value) * lootScale * 0.01f * (1.f + lootFind);
	}

	uint32_t DeathDropRule::DrawCount(uint32_t npcType, uint32_t players, LootRandom& random) {
		switch (npcType) {
			case 0: case 1: case 5: return 1;
			case 2: return random.Below(2 * players + 1) + 3 * players;
			case 4: case 7: return players;
			default: return 0;
		}
	}

	uint32_t DeathDropRule::LootDrops(uint32_t npcType, uint32_t players, int32_t value, float lootFind, LootRandom& random) {
		const float chance = LootChance(players, value, lootFind);
		const uint32_t draws = DrawCount(npcType, players, random);
		uint32_t drops = 0;
		for (uint32_t i = 0; i < draws; ++i) {
			drops += random.Unit() < chance ? 1 : 0;
		}
		return drops;
	}

	const char* LootNounForRarity(uint32_t rarity) {
		switch (rarity) {
			case 0: return "loot_container_white.Noun";
			case 1: return "loot_container_green.Noun";
			case 2: return "Loot_Drop.Noun";
			case 3: return "loot_container_purple.Noun";
			default: return nullptr;
		}
	}

	std::optional<LootItem> RollInLevelItem(uint32_t difficulty, const LootPreferences& prefs, const LootCatalog& catalog, LootRandom& random) {
		if (difficulty < 1) {
			return std::nullopt;
		}
		const auto chances = prefs.Rarity(DifficultySplit::Of(difficulty).tier);
		LootRollParams params;
		params.difficulty = difficulty;
		params.unique = false;
		params.uncommonChance = chances.uncommon;
		params.rareChance = chances.rare;
		params.epicChance = chances.epic;
		return RollLoot(params, prefs, catalog, random);
	}
}
