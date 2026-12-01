
// Include
#include "crystaldrops.h"

#include <pugixml.hpp>

// Game
namespace Game {
	CrystalTuning CrystalTuning::FromXml(const pugi::xml_node& root) {
		CrystalTuning tuning;
		tuning.threeInARowBonusPercent = root.child("threeInARowBonusPercent").text().as_float();
		for (const auto& entry : root.child("CrystalLevel").children("entry")) {
			tuning.levels.push_back({ entry.child("offset").text().as_int(), entry.child("probability").text().as_float() });
		}
		for (const auto& entry : root.child("crystal").children("entry")) {
			Crystal crystal;
			crystal.minLevel = entry.child("minLevel").text().as_int();
			crystal.maxLevel = entry.child("maxLevel").text().as_int();
			crystal.weight = entry.child("weight").text().as_int();
			crystal.noun = entry.child("mpNoun").text().as_string();
			tuning.crystals.push_back(std::move(crystal));
		}
		return tuning;
	}

	int32_t CrystalTuning::RollLevel(uint32_t difficulty, LootRandom& random) const {
		const auto split = DifficultySplit::Of(difficulty);
		const auto level = static_cast<int32_t>(split.sub + 10 * split.tier);
		const float unit = random.Unit();
		float cumulative = 0;
		for (const auto& entry : levels) {
			cumulative += entry.probability;
			if (cumulative > unit) {
				return level + entry.offset;
			}
		}
		return level;
	}

	const CrystalTuning::Crystal* CrystalTuning::RollCrystal(int32_t level, LootRandom& random) const {
		std::vector<const Crystal*> eligible;
		int32_t total = 0;
		for (const auto& crystal : crystals) {
			if (crystal.minLevel <= level && level <= crystal.maxLevel) {
				eligible.push_back(&crystal);
				total += crystal.weight;
			}
		}
		const float unit = random.Unit();
		if (total <= 0) {
			return nullptr;
		}
		float cumulative = 0;
		for (const auto* crystal : eligible) {
			cumulative += static_cast<float>(crystal->weight) / static_cast<float>(total);
			if (unit < cumulative) {
				return crystal;
			}
		}
		return nullptr;
	}

	bool CrystalDropRule::Passes(uint32_t difficulty, int32_t value, float crystalFind, LootRandom& random) {
		if (difficulty < minDifficulty) {
			return false;
		}
		const float chance = static_cast<float>(value) * valueScale * (1.f + crystalFind);
		return static_cast<int32_t>(random.Below(100)) < static_cast<int32_t>(chance);
	}

	uint32_t CrystalDropRule::Rounds(uint32_t npcType, uint32_t players, LootRandom& random) {
		if (npcType == 2) {
			return (random.Unit() > 0.5f ? 2u : 1u) * players;
		}
		return npcType <= 7 ? players : 0;
	}
}
