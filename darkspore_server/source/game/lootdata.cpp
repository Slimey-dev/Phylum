
// Include
#include "lootdata.h"

#include "config.h"
#include "lootrules.h"

#include "utils/dbpf.h"

#include <pugixml.hpp>

#include <atomic>
#include <format>
#include <iostream>
#include <mutex>

// Game
namespace Game {
	namespace {
		std::mutex gLootDataMutex;
		std::shared_ptr<const LootTables> gLootData;

		std::shared_ptr<const LootTables> Empty() {
			static const auto empty = std::make_shared<const LootTables>();
			return empty;
		}
	}

	std::string LootTables::PackagePath() {
		const auto& configured = Config::Get(CONFIG_LOOT_PACKAGE_PATH);
		return configured.empty() ? std::string("data/../../../Data/AssetData_Binary.package") : configured;
	}

	void LootTables::LoadAtStartup() {
		auto data = std::make_shared<LootTables>();
		std::string problems;
		try {
			// Opened through the data link, so ".." is resolved by the OS: from DarksporeBin/Server and from
			// a folder whose data is a symlink to it, the package is Darkspore/Data's. Read only.
			const auto package = utils::DbpfPackage::Open(PackagePath());
			data->catalog = LootCatalog::FromPackage(package);
		} catch (const std::exception& e) {
			problems += std::format(" package: {};", e.what());
		}
		try {
			pugi::xml_document document;
			const auto parsed = document.load_file(preferencesPath);
			if (!parsed) {
				problems += std::format(" preferences: {} ({});", preferencesPath, parsed.description());
			} else {
				data->preferences = LootPreferences::FromXml(document.child("lootpreferences"));
			}
		} catch (const std::exception& e) {
			problems += std::format(" preferences: {};", e.what());
		}

		{
			pugi::xml_document document;
			if (document.load_file(crystalTuningPath)) {
				data->crystals = CrystalTuning::FromXml(document.child("crystaltuning"));
			} else {
				problems += std::format(" crystals: cannot read {};", crystalTuningPath);
			}
		}

		// The game's own LootRules.lua, alone in its own Lua state (lootrules.h).
		if (auto rules = LootRulesScript::FromFile(rulesPath)) {
			data->rules = std::move(*rules);
		} else {
			problems += std::format(" rules: {};", rules.error());
		}

		data->status = std::format("rigblocks={} suffixes={} prefixes={} skipped={} preferences={} rules={} crystals={}{}",
			data->catalog.Rigblocks().size(), data->catalog.Suffixes().size(), data->catalog.Prefixes().size(),
			data->catalog.Skipped(), data->preferences.Loaded() ? "yes" : "no", data->rules ? "yes" : "no", data->crystals.crystals.size(),
			problems.empty() ? "" : " problems:" + problems);
		std::cout << "LOOT " << (data->Usable() ? "loaded " : "NOT usable ") << data->status << std::endl;
		SetForCheck(std::move(data));
	}

	std::shared_ptr<const LootTables> LootTables::Get() {
		std::lock_guard lock(gLootDataMutex);
		return gLootData ? gLootData : Empty();
	}

	void LootTables::SetForCheck(std::shared_ptr<const LootTables> data) {
		std::lock_guard lock(gLootDataMutex);
		gLootData = std::move(data);
	}
}
