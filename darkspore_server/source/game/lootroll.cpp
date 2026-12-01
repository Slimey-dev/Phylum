
// Include
#include "lootroll.h"

#include <algorithm>
#include <cmath>
#include <vector>

// Game
namespace Game {
	DifficultySplit DifficultySplit::Of(uint32_t difficulty) {
		DifficultySplit split;
		split.tier = difficulty / levelsPerTier + 1;
		split.sub = difficulty % levelsPerTier;
		if (split.sub == 0) {
			split.tier -= 1;
			split.sub = levelsPerTier;
		}
		return split;
	}

	int32_t ItemLevel(const LootPreferences& prefs, uint32_t difficulty, uint32_t rarity, bool bonus, uint32_t planets) {
		const auto split = DifficultySplit::Of(difficulty);
		const bool lastSub = split.sub == DifficultySplit::levelsPerTier;
		int32_t planetsTerm = 0;
		if (planets > 1 && !lastSub) {
			planetsTerm = static_cast<int32_t>(std::min<uint32_t>(planets - 1, 3));
		}
		const int32_t uniqueLastBonus = (rarity >= 4 && lastSub) ? prefs.lastMinorLevelBonus : 0;
		const int32_t bonusTerm = bonus ? prefs.lastMinorLevelBonus : 0;
		const int32_t rarityTerm = (rarity < 4 ? static_cast<int32_t>(rarity) - 1 : static_cast<int32_t>(rarity) - 4) * prefs.rarityLevelMultiplier;
		return rarityTerm + prefs.majorLevelMultiplier * static_cast<int32_t>(split.tier) +
			prefs.minorLevelMultiplier * static_cast<int32_t>(split.sub) + bonusTerm + uniqueLastBonus + planetsTerm;
	}

	int32_t ItemLevel(uint32_t difficulty, uint32_t rarity, bool bonus, uint32_t planets) {
		static const LootPreferences defaults;
		return ItemLevel(defaults, difficulty, rarity, bonus, planets);
	}

	float MtLootRandom::Unit() {
		// uniform_real_distribution<float> can round up to 1; the client's draw stays below it.
		const float unit = std::uniform_real_distribution<float>(0.f, 1.f)(mGenerator);
		return unit < 1.f ? unit : std::nextafter(1.f, 0.f);
	}

	uint32_t MtLootRandom::Below(uint32_t n) {
		if (n <= 1) {
			return 0;
		}
		return std::uniform_int_distribution<uint32_t>(0, n - 1)(mGenerator);
	}

	uint32_t RarityForLootRoll(uint32_t roll, bool unique, float uncommonChance, float rareChance, float epicChance) {
		const uint32_t base = unique ? 3 : 0;
		uint32_t rarity = unique ? 4 : 0;
		const float r = static_cast<float>(roll);
		if (unique || 100.f - uncommonChance < r) {
			rarity = base + 1;
			if (100.f - rareChance < r) {
				rarity = base + 2;
				if (100.f - epicChance < r) {
					rarity = base + 3;
				}
			}
		}
		return rarity;
	}

	bool RigblockEligible(const LootRigblockRecord& record, bool unique, uint32_t slot, uint32_t science, int32_t level) {
		return record.isUnique == unique && (record.partMask & slot) != 0 && (record.sciMask & science) != 0 &&
			record.minLevel <= level && level <= record.maxLevel;
	}

	bool SuffixEligible(const LootSuffixRecord& record, uint32_t rarity, uint32_t slot, uint32_t rigScience, int32_t level) {
		return record.isUnique == (rarity > 3) && (rarity != 0 || record.isBasic) && (record.partMask & slot) != 0 &&
			(record.sciMask & rigScience) != 0 && record.minLevel <= level && level <= record.maxLevel;
	}

	bool PrefixEligible(const LootPrefixRecord& record, uint32_t slot, uint32_t rigScience, int32_t level) {
		return (record.partMask & slot) != 0 && (record.sciMask & rigScience) != 0 && record.minLevel <= level && level <= record.maxLevel;
	}

	bool RarityNeedsPrefix(uint32_t rarity) {
		return rarity == 2 || rarity == 3 || rarity == 5 || rarity == 6;
	}

	bool RarityNeedsSecondPrefix(uint32_t rarity) {
		return rarity == 3 || rarity == 6;
	}

	std::optional<LootItem> RollLoot(const LootRollParams& params, const LootPreferences& prefs, const LootCatalog& catalog, LootRandom& random) {
		const auto slots = prefs.SlotTable(params.difficulty);
		const auto sciences = prefs.ScienceTable(params.difficulty);
		if (slots.entries.empty()) {
			return std::nullopt;
		}

		LootItem item;
		item.slot = slots.Draw(random.Unit());
		if (params.difficulty == 1 || (item.slot & LootSlot::weapon) != 0) {
			item.science = LootScience::all;
		} else {
			item.science = sciences.Draw(random.Unit());
		}
		if (params.forcedScience) {
			item.science = *params.forcedScience;
		}

		const float scaled = random.Unit() * 100.f;
		item.roll = static_cast<uint32_t>(std::ceil(scaled));
		item.rarity = RarityForLootRoll(item.roll, params.unique, params.uncommonChance, params.rareChance, params.epicChance);
		item.itemLevel = ItemLevel(prefs, params.difficulty, item.rarity, params.bonus, params.planets);

		std::vector<const LootRigblockRecord*> rigblocks;
		for (const auto& record : catalog.Rigblocks()) {
			if (RigblockEligible(record, params.unique, item.slot, item.science, item.itemLevel)) {
				rigblocks.push_back(&record);
			}
		}
		if (rigblocks.empty()) {
			return std::nullopt;
		}
		const auto* rig = rigblocks[random.Below(static_cast<uint32_t>(rigblocks.size()))];
		item.rigblock = rig->id;

		std::vector<const LootSuffixRecord*> suffixes;
		for (const auto& record : catalog.Suffixes()) {
			if (SuffixEligible(record, item.rarity, item.slot, rig->sciMask, item.itemLevel)) {
				suffixes.push_back(&record);
			}
		}
		if (suffixes.empty()) {
			return std::nullopt;
		}
		item.suffix = suffixes[random.Below(static_cast<uint32_t>(suffixes.size()))]->id;

		if (RarityNeedsPrefix(item.rarity)) {
			std::vector<const LootPrefixRecord*> prefixes;
			for (const auto& record : catalog.Prefixes()) {
				if (PrefixEligible(record, item.slot, rig->sciMask, item.itemLevel)) {
					prefixes.push_back(&record);
				}
			}
			if (prefixes.empty()) {
				return std::nullopt;
			}
			const auto n = static_cast<uint32_t>(prefixes.size());
			const auto first = random.Below(n);
			item.prefix = prefixes[first]->id;
			if (RarityNeedsSecondPrefix(item.rarity)) {
				// A different index while there is more than one; with one, the same prefix twice.
				uint32_t second = first;
				do {
					second = random.Below(n);
				} while (second == first && n > 1);
				item.prefixSecondary = prefixes[second]->id;
			}
		}
		return item;
	}

	std::string_view CashOutSourceName(CashOutSource source) {
		switch (source) {
			case CashOutSource::Rolled: return "Rolled";
			case CashOutSource::AllScience: return "AllScience";
			case CashOutSource::FirstEligible: return "FirstEligible";
			case CashOutSource::Placeholder: return "Placeholder";
		}
		return "?";
	}

	CashOutItem RollCashOutItem(uint32_t difficulty, uint32_t rarifiedChance, uint32_t purifiedChance, uint32_t planets,
		const LootPreferences& prefs, const LootCatalog& catalog, LootRandom& random) {
		LootRollParams params;
		params.difficulty = difficulty;
		params.unique = true;
		params.rareChance = static_cast<float>(rarifiedChance);
		params.epicChance = static_cast<float>(purifiedChance);
		params.bonus = false;
		params.planets = planets;
		for (int i = 0; i < cashOutRetries; ++i) {
			if (auto item = RollLoot(params, prefs, catalog, random)) {
				return { *item, CashOutSource::Rolled };
			}
		}
		params.forcedScience = LootScience::all;
		if (auto item = RollLoot(params, prefs, catalog, random)) {
			return { *item, CashOutSource::AllScience };
		}

		// The first unique rigblock eligible at the Special level, in any slot of the table, with its
		// first eligible unique suffix.
		const int32_t level = ItemLevel(prefs, difficulty, LootRarity::special, false, planets);
		const auto slots = prefs.SlotTable(difficulty);
		for (const auto& rig : catalog.Rigblocks()) {
			for (const auto& slotEntry : slots.entries) {
				if (!RigblockEligible(rig, true, slotEntry.bit, LootScience::all, level)) {
					continue;
				}
				for (const auto& suffix : catalog.Suffixes()) {
					if (SuffixEligible(suffix, LootRarity::special, slotEntry.bit, rig.sciMask, level)) {
						LootItem item;
						item.rigblock = rig.id;
						item.suffix = suffix.id;
						item.itemLevel = level;
						item.rarity = LootRarity::special;
						item.roll = 1;
						item.slot = slotEntry.bit;
						item.science = LootScience::all;
						return { item, CashOutSource::FirstEligible };
					}
				}
			}
		}

		// The old placeholder: a LootRigblock from 2..1573 (1 and 10001 are missing from the server's
		// asset catalog), Special, no affix.
		LootItem item;
		item.rigblock = 2 + random.Below(1572);
		item.itemLevel = level;
		item.rarity = LootRarity::special;
		item.roll = 1;
		return { item, CashOutSource::Placeholder };
	}
}
