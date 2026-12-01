
// Include
#include "lootcheck.h"

#include "difficultytuning.h"
#include "lootdata.h"
#include "lootroll.h"
#include "lootrules.h"

#include <set>

#include <pugixml.hpp>

#include <filesystem>
#include <format>

// Game
namespace Game {
	namespace {
		uint32_t ListMask(const pugi::xml_node& list, uint32_t (*bit)(std::string)) {
			uint32_t mask = 0;
			for (const auto& entry : list.children("entry")) {
				mask |= bit(entry.child("name").text().as_string());
			}
			return mask;
		}

		bool XmlTrue(const pugi::xml_node& node) {
			const std::string text = node.text().as_string();
			return text == "true" || text == "1";
		}

		// loot-catalog-loads: the record counts of the demo's package and a few records checked by hand
		// against the client binary's own records (notes: research-data/*.json).
		void CheckCatalogLoads(const LootTables& data, const LootCheck::ReportFn& report) {
			const auto& catalog = data.catalog;
			const auto* rig = catalog.FindRigblock(1285);
			const bool rigGood = rig && rig->partMask == LootSlot::defense && rig->minLevel == 6;
			std::string basic;
			size_t basicCount = 0;
			for (const auto& suffix : catalog.Suffixes()) {
				if (suffix.isBasic) {
					basic += std::format("{}{}", basicCount++ ? "," : "", suffix.id);
				}
			}
			const auto* prefix = catalog.FindPrefix(140);
			const bool prefixGood = prefix && prefix->partMask == 0 && prefix->classMask == 7 && prefix->sciMask == 8;
			report("loot-catalog-loads",
				catalog.Rigblocks().size() == 2408 && catalog.Suffixes().size() == 328 && catalog.Prefixes().size() == 338 &&
					catalog.Skipped() == 0 && rigGood && basic == "5,6,7" && prefixGood && data.preferences.Loaded(),
				std::format("status=[{}] rig1285={} basic={} prefix140={}", data.status, rigGood, basic, prefixGood));
		}

		// loot-catalog-agrees-with-the-xml: rigblocks and suffixes against serverdata's XML (which keeps
		// their lists intact), prefix masks against the record's own list strings (the prefix XML lost the
		// first letters of its first list entries).
		void CheckCatalogAgreesWithXml(const LootTables& data, const LootCheck::ReportFn& report) {
			const auto& catalog = data.catalog;
			size_t rigChecked = 0, rigWrong = 0, sufChecked = 0, sufWrong = 0, preWrong = 0;
			std::string firstWrong;
			std::error_code error;
			for (const auto& file : std::filesystem::directory_iterator("data/serverdata/lootrigblock", error)) {
				pugi::xml_document document;
				document.load_file(file.path().c_str());
				const auto root = document.child("lootrigblock");
				if (!root) {
					continue;
				}
				++rigChecked;
				const auto* record = catalog.FindRigblock(root.child("rigblockId").text().as_uint());
				const bool same = record && record->minLevel == root.child("minLevel").text().as_int() &&
					record->maxLevel == root.child("maxLevel").text().as_int() &&
					record->isUnique == XmlTrue(root.child("isUnique")) &&
					record->partMask == LootSlotBit(root.child("rigblockPartType").text().as_string()) &&
					record->classMask == ListMask(root.child("classTypes"), LootClassBit) &&
					record->sciMask == ListMask(root.child("scienceTypes"), LootScienceBit);
				if (!same) {
					++rigWrong;
					if (firstWrong.empty()) firstWrong = file.path().filename().string();
				}
			}
			for (const auto& file : std::filesystem::directory_iterator("data/serverdata/lootsuffix", error)) {
				// The suffix files have tags with '%' in them, past the fields read here; pugixml keeps what
				// it parsed before them.
				pugi::xml_document document;
				document.load_file(file.path().c_str());
				const auto root = document.child("lootsuffix");
				if (!root) {
					continue;
				}
				++sufChecked;
				const auto* record = catalog.FindSuffix(root.child("suffixId").text().as_uint());
				const bool same = record && record->minLevel == root.child("minLevel").text().as_int() &&
					record->maxLevel == root.child("maxLevel").text().as_int() &&
					record->isUnique == XmlTrue(root.child("isUnique")) && record->isBasic == XmlTrue(root.child("isBasic")) &&
					record->partMask == ListMask(root.child("partTypes"), LootSlotBit) &&
					record->classMask == ListMask(root.child("classTypes"), LootClassBit) &&
					record->sciMask == ListMask(root.child("scienceTypes"), LootScienceBit);
				if (!same) {
					++sufWrong;
					if (firstWrong.empty()) firstWrong = file.path().filename().string();
				}
			}
			for (const auto& prefix : catalog.Prefixes()) {
				if (prefix.partMask != prefix.partMaskFromStrings || prefix.classMask != prefix.classMaskFromStrings ||
					prefix.sciMask != prefix.sciMaskFromStrings) {
					++preWrong;
					if (firstWrong.empty()) firstWrong = std::format("prefix{}", prefix.id);
				}
			}
			report("loot-catalog-agrees-with-the-xml",
				rigChecked == 2408 && sufChecked == 328 && rigWrong == 0 && sufWrong == 0 && preWrong == 0 && catalog.Prefixes().size() == 338,
				std::format("rigblocks={}/{} wrong suffixes={}/{} wrong prefixMasks={} wrong first={}", rigWrong, rigChecked, sufWrong,
					sufChecked, preWrong, firstWrong.empty() ? "-" : firstWrong));
		}

		// The item's records are the ones the client's filters would take at its slot, science and level.
		bool ItemEligible(const LootCatalog& catalog, const LootItem& item, bool unique) {
			const auto* rig = catalog.FindRigblock(item.rigblock);
			const auto* suffix = catalog.FindSuffix(item.suffix);
			if (!rig || !suffix || !RigblockEligible(*rig, unique, item.slot, item.science, item.itemLevel) ||
				!SuffixEligible(*suffix, item.rarity, item.slot, rig->sciMask, item.itemLevel)) {
				return false;
			}
			if (RarityNeedsPrefix(item.rarity)) {
				const auto* prefix = catalog.FindPrefix(item.prefix);
				if (!prefix || !PrefixEligible(*prefix, item.slot, rig->sciMask, item.itemLevel)) {
					return false;
				}
			}
			return true;
		}

		// loot-rolls-at-1-1-are-never-empty: the real catalog at difficulty 1, a fixed seed. In-level rolls
		// at tier 1's chances (20, 0, 0) are Common or Uncommon at levels 6 and 11; cash-out rolls at
		// (17, 0), the chances 2/1/2 medals give, are Special or Rarified at 11 and 16, never a fallback.
		void CheckRollsAtOneOne(const LootTables& data, const LootCheck::ReportFn& report) {
			MtLootRandom random(20261128);
			const auto chances = data.preferences.Rarity(DifficultySplit::Of(1).tier);
			std::set<uint32_t> rarities, levels, cashRarities, cashLevels;
			size_t empty = 0, ineligible = 0, fallbacks = 0, cashIneligible = 0, rarifiedWithoutPrefix = 0;
			for (int i = 0; i < 2000; ++i) {
				LootRollParams params;
				params.difficulty = 1;
				params.uncommonChance = chances.uncommon;
				params.rareChance = chances.rare;
				params.epicChance = chances.epic;
				const auto item = RollLoot(params, data.preferences, data.catalog, random);
				if (!item) {
					++empty;
					continue;
				}
				rarities.insert(item->rarity);
				levels.insert(static_cast<uint32_t>(item->itemLevel));
				ineligible += !ItemEligible(data.catalog, *item, false);
			}
			for (int i = 0; i < 2000; ++i) {
				const auto result = RollCashOutItem(1, 17, 0, 1, data.preferences, data.catalog, random);
				fallbacks += result.source != CashOutSource::Rolled;
				cashRarities.insert(result.item.rarity);
				cashLevels.insert(static_cast<uint32_t>(result.item.itemLevel));
				cashIneligible += !ItemEligible(data.catalog, result.item, true);
				rarifiedWithoutPrefix += result.item.rarity == LootRarity::rarified && result.item.prefix == 0;
			}
			const auto list = [](const std::set<uint32_t>& values) {
				std::string text;
				for (const auto value : values) {
					text += std::format("{}{}", text.empty() ? "" : ",", value);
				}
				return text;
			};
			report("loot-rolls-at-1-1-are-never-empty",
				data.Usable() && empty == 0 && ineligible == 0 && rarities == std::set<uint32_t> { 0, 1 } && levels == std::set<uint32_t> { 6, 11 } &&
					fallbacks == 0 && cashIneligible == 0 && rarifiedWithoutPrefix == 0 && cashRarities == std::set<uint32_t> { 4, 5 } &&
					cashLevels == std::set<uint32_t> { 11, 16 },
				std::format("chances={}/{}/{} empty={} ineligible={} rarities={} levels={} cashFallbacks={} cashIneligible={} "
					"rarifiedWithoutPrefix={} cashRarities={} cashLevels={}", chances.uncommon, chances.rare, chances.epic, empty, ineligible,
					list(rarities), list(levels), fallbacks, cashIneligible, rarifiedWithoutPrefix, list(cashRarities), list(cashLevels)));
		}

		// item-levels-match-itemlevelrange: DifficultyTuning's ItemLevelRange (its y is the Special level,
		// x from d = 2 the Uncommon one) against the ported 0x9cadd0, with the game's LootPreferences.
		void CheckItemLevelsMatchRange(const LootTables& data, const LootCheck::ReportFn& report) {
			const auto& tuning = DifficultyTuning::Game();
			std::string wrong;
			for (uint32_t d = 1; d <= 8; ++d) {
				const auto [x, y] = tuning.GetItemLevelRange(d);
				const auto special = ItemLevel(data.preferences, d, LootRarity::special, false, 1);
				const auto uncommon = ItemLevel(data.preferences, d, LootRarity::uncommon, false, 1);
				if (static_cast<int32_t>(y) != special || (d >= 2 && static_cast<int32_t>(x) != uncommon)) {
					wrong += std::format(" d{}:{}/{}vs{}/{}", d, x, y, uncommon, special);
				}
			}
			report("item-levels-match-itemlevelrange", tuning.ItemLevelRangeCount() >= 8 && wrong.empty() && data.preferences.Loaded(),
				std::format("ranges={} wrong={}", tuning.ItemLevelRangeCount(), wrong.empty() ? "-" : wrong));
		}

		// loot-rules-match-the-worked-examples: the game's own LootRules.lua, as loaded at startup, against
		// examples worked by hand from its arithmetic (notes: research-data/lootrules-examples.txt).
		void CheckRulesMatchWorkedExamples(const LootTables& data, const LootCheck::ReportFn& report) {
			if (!data.rules) {
				report("loot-rules-match-the-worked-examples", false, "LootRules.lua not loaded: " + data.status);
				return;
			}
			struct Example {
				uint32_t planets, tier, gold, silver, bronze, none;
				bool bonus;
				double lootFind;
				LootChances expected;
			};
			const Example examples[] = {
				{ 1, 1, 3, 0, 0, 0, false, 0, { 1, 18, 0 } },
				{ 1, 5, 1, 1, 1, 0, false, 0, { 1, 10, 1 } },
				{ 2, 3, 2, 2, 2, 0, false, 0, { 2, 14, 0 } },
				{ 3, 10, 4, 3, 2, 0, true, 0.1, { 3, 31, 5 } },
				{ 4, 18, 12, 0, 0, 0, true, 0, { 4, 45, 14 } },
				{ 6, 18, 18, 0, 0, 0, false, 0, { 4, 38, 11 } },
				{ 1, 1, 0, 0, 0, 3, false, 0, { 1, 0, 0 } },
				{ 1, 1, 2, 1, 2, 0, false, 0, { 1, 17, 0 } },
				{ 2, 1, 4, 2, 4, 0, false, 0, { 2, 21, 0 } },
			};
			std::string wrong;
			for (const auto& example : examples) {
				LootMedals medals { example.gold, example.silver, example.bronze, example.none };
				const auto chances = data.rules->Chances(example.planets, example.tier, medals, example.bonus, example.lootFind);
				if (!chances || !(*chances == example.expected)) {
					wrong += std::format(" ({},{},{},{},{},{})->{}", example.planets, example.tier, example.gold, example.silver,
						example.bronze, example.none, chances ? std::format("{}/{}/{}", chances->slots, chances->rareChance, chances->epicChance) : chances.error());
				}
			}
			struct Overall {
				uint32_t gold, silver, bronze, none;
				int32_t expected;
			};
			const Overall overall[] = { { 3, 0, 0, 0, 4 }, { 2, 1, 0, 0, 3 }, { 0, 3, 0, 0, 3 }, { 1, 1, 1, 0, 3 }, { 0, 0, 3, 0, 2 }, { 0, 0, 0, 3, 1 } };
			for (const auto& example : overall) {
				const auto medal = data.rules->OverallMedal({ example.gold, example.silver, example.bronze, example.none });
				if (!medal || *medal != example.expected) {
					wrong += std::format(" medal({},{},{},{})->{}", example.gold, example.silver, example.bronze, example.none,
						medal ? std::to_string(*medal) : medal.error());
				}
			}
			report("loot-rules-match-the-worked-examples", wrong.empty(), std::format("examples={} wrong={}",
				std::size(examples) + std::size(overall), wrong.empty() ? "-" : wrong));
		}
	}

	void LootCheck::RunDataChecks(const ReportFn& report) {
		const auto data = LootTables::Get();
		CheckCatalogLoads(*data, report);
		CheckCatalogAgreesWithXml(*data, report);
		CheckRollsAtOneOne(*data, report);
		CheckItemLevelsMatchRange(*data, report);
		CheckRulesMatchWorkedExamples(*data, report);
	}
}
