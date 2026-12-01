
// Include
#include "lootpreferences.h"

#include "lootcatalog.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

// Game
namespace Game {
	namespace {
		std::vector<float> CommaList(const char* text) {
			std::vector<float> values;
			std::stringstream stream(text ? text : "");
			std::string item;
			while (std::getline(stream, item, ',')) {
				try {
					values.push_back(std::stof(item));
				} catch (const std::exception&) {
					values.push_back(0.f);
				}
			}
			return values;
		}

		LootTable Build(const std::vector<LootWeight>& weights, uint32_t difficulty) {
			LootTable table;
			float total = 0;
			for (const auto& weight : weights) {
				if (difficulty < weight.minDropLevel || weight.weight <= 0) {
					continue;
				}
				table.entries.push_back({ 0.f, weight.weight, weight.bit });
				total += weight.weight;
			}
			if (total <= 0) {
				table.entries.clear();
				return table;
			}
			for (auto& entry : table.entries) {
				entry.share = entry.share / total;
			}
			// 0x9cc5f0 sorts the normalised entries before the cumulative weights are built. Its order
			// only decides which bit a given draw maps to; the shares do not change. Sorted by share, then
			// bit, so the result never depends on the XML's order.
			std::sort(table.entries.begin(), table.entries.end(), [](const auto& a, const auto& b) {
				return a.share != b.share ? a.share < b.share : a.bit < b.bit;
			});
			float cumulative = 0;
			for (auto& entry : table.entries) {
				cumulative += entry.share;
				entry.cumulative = cumulative;
			}
			// A float sum may end just below 1; the last entry takes everything up to it.
			table.entries.back().cumulative = 1.f;
			return table;
		}
	}

	uint32_t LootTable::Draw(float unit) const {
		for (const auto& entry : entries) {
			if (unit <= entry.cumulative) {
				return entry.bit;
			}
		}
		return entries.empty() ? 0 : entries.back().bit;
	}

	float LootTable::Share(uint32_t bit) const {
		float share = 0;
		for (const auto& entry : entries) {
			if (entry.bit == bit) {
				share += entry.share;
			}
		}
		return share;
	}

	LootPreferences LootPreferences::FromXml(const pugi::xml_node& root) {
		LootPreferences prefs;
		const auto number = [&root](const char* name, float fallback) {
			const auto node = root.child(name);
			return node ? node.text().as_float(fallback) : fallback;
		};
		const auto level = [&root](const char* name) {
			const auto node = root.child(name);
			return node ? node.text().as_uint(0) : 0u;
		};

		prefs.slots = {
			{ number("slotChance_Defense", 0), level("minDropLevel_Defense"), LootSlot::defense },
			{ number("slotChance_Offense", 0), level("minDropLevel_Offense"), LootSlot::offense },
			{ number("slotChance_Utility", 0), level("minDropLevel_Utility"), LootSlot::utility },
			{ number("slotChance_Hand", 0), level("minDropLevel_Hands"), LootSlot::hand },
			{ number("slotChance_Foot", 0), level("minDropLevel_Feet"), LootSlot::foot },
			{ number("slotChance_Weapon", 0), level("minDropLevel_Weapons"), LootSlot::weapon },
		};
		prefs.sciences = {
			{ number("scienceChance_Tech", 0), 0, LootScience::cyber },
			{ number("scienceChance_Quantum", 0), 0, LootScience::chrono },
			{ number("scienceChance_Bio", 0), 0, LootScience::bio },
			{ number("scienceChance_Plasma", 0), 0, LootScience::plasma },
			{ number("scienceChance_Necro", 0), 0, LootScience::necro },
		};
		prefs.basicChances = CommaList(root.child("npcDropRarityChances_Basic").text().as_string(nullptr));
		prefs.uncommonChances = CommaList(root.child("npcDropRarityChances_Uncommon").text().as_string(nullptr));
		prefs.rareChances = CommaList(root.child("npcDropRarityChances_Rare").text().as_string(nullptr));
		prefs.epicChances = CommaList(root.child("npcDropRarityChances_Epic").text().as_string(nullptr));
		prefs.majorLevelMultiplier = root.child("majorLevelMultiplier").text().as_int(10);
		prefs.minorLevelMultiplier = root.child("minorLevelMultiplier").text().as_int(1);
		prefs.lastMinorLevelBonus = root.child("lastMinorLevelBonus").text().as_int(6);
		prefs.rarityLevelMultiplier = root.child("rarityLevelMultiplier").text().as_int(5);
		prefs.itemCostMultiplier = number("itemCost_Multiplier", 20.f);
		prefs.itemCostLevelPower = number("itemCost_LevelPower", 1.03f);
		prefs.itemCostRoundingVal = root.child("itemCost_RoundingVal").text().as_int(10);
		return prefs;
	}

	LootTable LootPreferences::SlotTable(uint32_t difficulty) const {
		return Build(slots, difficulty);
	}

	LootTable LootPreferences::ScienceTable(uint32_t difficulty) const {
		return Build(sciences, difficulty);
	}

	RarityChances LootPreferences::Rarity(uint32_t tier) const {
		const auto at = [tier](const std::vector<float>& list) {
			if (list.empty()) {
				return 0.f;
			}
			return list[std::min<size_t>(tier, list.size() - 1)];
		};
		return { at(uncommonChances), at(rareChances), at(epicChances) };
	}

	uint32_t LootPreferences::ItemCost(uint32_t level) const {
		const double rounding = itemCostRoundingVal > 0 ? itemCostRoundingVal : 1;
		const double cost = itemCostMultiplier * std::pow(static_cast<double>(itemCostLevelPower), static_cast<double>(level));
		return static_cast<uint32_t>(std::lround(cost / rounding) * rounding);
	}
}
