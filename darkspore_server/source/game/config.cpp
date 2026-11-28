
// Include
#include "config.h"
#include "version.h"

#include <pugixml.hpp>

#include <array>
#include <iostream>
#include <string>
#include <vector>

#ifdef _MSC_VER
#include <string.h>
#define STRCMP_CASE_SENSITIVE _stricmp
#else
#include <strings.h>
#define STRCMP_CASE_SENSITIVE strcasecmp
#endif

// Game
namespace Game {
	// Config
	std::array<std::string, CONFIG_END> Config::mConfig;

	std::string Config::RecapVersion() {
		return RECAP_VERSION_STRING;
	}

	void Config::Load(const std::string& path) {
		const auto get_path_value = [](std::string& value) -> std::string& {
			if (value.back() != '/') {
				value.push_back('/');
			}
			return value;
		};

		const auto parse_config_value = [&](pugi::xml_node& node) {
			std::string name = node.attribute("key").value();
			std::string value = node.attribute("value").value();
			if (name == "SKIP_LAUNCHER") {
				mConfig[CONFIG_SKIP_LAUNCHER] = value;
			} else if (name == "VERSION_LOCKED") {
				mConfig[CONFIG_VERSION_LOCKED] = value;
			} else if (name == "SINGLEPLAYER_ONLY") {
				mConfig[CONFIG_SINGLEPLAYER_ONLY] = value;
			} else if (name == "SERVER_HOST") {
				mConfig[CONFIG_SERVER_HOST] = value;
			} else if (name == "SERVER_REDIRECTOR_PORT") {
				mConfig[CONFIG_SERVER_REDIRECTOR_PORT] = value;
			} else if (name == "SERVER_BLAZE_PORT") {
				mConfig[CONFIG_SERVER_BLAZE_PORT] = value;
			} else if (name == "SERVER_PSS_PORT") {
				mConfig[CONFIG_SERVER_PSS_PORT] = value;
			} else if (name == "SERVER_TICK_PORT") {
				mConfig[CONFIG_SERVER_TICK_PORT] = value;
			} else if (name == "SERVER_TELEMETRY_PORT") {
				mConfig[CONFIG_SERVER_TELEMETRY_PORT] = value;
			} else if (name == "SERVER_QOS_PORT") {
				mConfig[CONFIG_SERVER_QOS_PORT] = value;
			} else if (name == "SERVER_HTTP_PORT") {
				mConfig[CONFIG_SERVER_HTTP_PORT] = value;
			} else if (name == "SERVER_HTTP_TELEMETRY_PORT") {
				mConfig[CONFIG_SERVER_HTTP_TELEMETRY_PORT] = value;
			} else if (name == "SERVER_HTTP_QOS_PORT") {
				mConfig[CONFIG_SERVER_HTTP_QOS_PORT] = value;
			} else if (name == "STORAGE_PATH") {
				mConfig[CONFIG_STORAGE_PATH] = get_path_value(value);
			} else if (name == "WWW_STATIC_PATH") {
				mConfig[CONFIG_WWW_STATIC_PATH] = value;
			} else if (name == "DARKSPORE_INDEX_PAGE_PATH") {
				mConfig[CONFIG_DARKSPORE_INDEX_PAGE_PATH] = value;
			} else if (name == "TEMPLATE_CREATURE_PATH") {
				mConfig[CONFIG_TEMPLATE_CREATURE_PATH] = value;
			} else if (name == "TEST_MOB_HEALTH") {
				mConfig[CONFIG_TEST_MOB_HEALTH] = value;
			} else if (name == "ENEMY_SCALING") {
				mConfig[CONFIG_ENEMY_SCALING] = value;
			} else if (name == "TEST_FREE_MANA") {
				mConfig[CONFIG_TEST_FREE_MANA] = value;
			} else if (name == "TEST_ENEMIES_AT_SPAWN") {
				mConfig[CONFIG_TEST_ENEMIES_AT_SPAWN] = value;
			} else if (name == "AI_MOBS") {
				mConfig[CONFIG_AI_MOBS] = value;
			} else if (name == "DIRECTOR_SPAWNS") {
				mConfig[CONFIG_DIRECTOR_SPAWNS] = value;
			} else if (name == "LEVEL_OBJECTIVES") {
				mConfig[CONFIG_LEVEL_OBJECTIVES] = value;
			} else if (name == "LEVEL_END") {
				mConfig[CONFIG_LEVEL_END] = value;
			} else if (name == "SQUAD_DEATH") {
				mConfig[CONFIG_SQUAD_DEATH] = value;
			} else if (name == "TEST_EXIT_OPEN") {
				mConfig[CONFIG_TEST_EXIT_OPEN] = value;
			} else if (name == "EXIT_CIRCLE") {
				mConfig[CONFIG_EXIT_CIRCLE] = value;
			} else if (name == "DIRECTOR_ENCOUNTERS") {
				mConfig[CONFIG_DIRECTOR_ENCOUNTERS] = value;
			} else if (name == "DIRECTOR_STATE") {
				mConfig[CONFIG_DIRECTOR_STATE] = value;
			} else if (name == "DIRECTOR_FORCE_MARKERSETS") {
				mConfig[CONFIG_DIRECTOR_FORCE_MARKERSETS] = value;
			} else if (name == "ABILITY_UNLOCKS") {
				mConfig[CONFIG_ABILITY_UNLOCKS] = value;
			} else if (name == "ORB_DROPS") {
				mConfig[CONFIG_ORB_DROPS] = value;
			} else if (name == "RANDOM_SEED") {
				mConfig[CONFIG_RANDOM_SEED] = value;
			} else if (name == "TEMPLATE_CREATURE_PARTS_PATH") {
				mConfig[CONFIG_TEMPLATE_CREATURE_PARTS_PATH] = value;
			} else {
				std::cout << "Game::Config: Unknown config value '" << name << "'" << std::endl;
			}
		};

		mConfig[CONFIG_SKIP_LAUNCHER] = "false";
		mConfig[CONFIG_VERSION_LOCKED] = "false";
		mConfig[CONFIG_SINGLEPLAYER_ONLY] = "true";
		mConfig[CONFIG_SERVER_HOST] = "127.0.0.1";
		mConfig[CONFIG_SERVER_REDIRECTOR_PORT] = "42127";
		mConfig[CONFIG_SERVER_BLAZE_PORT] = "10041";
		mConfig[CONFIG_SERVER_PSS_PORT] = "8443";
		mConfig[CONFIG_SERVER_TICK_PORT] = "8999";
		mConfig[CONFIG_SERVER_TELEMETRY_PORT] = "9988";
		mConfig[CONFIG_SERVER_QOS_PORT] = "3659";
		mConfig[CONFIG_SERVER_HTTP_PORT] = "8081";
		mConfig[CONFIG_SERVER_HTTP_TELEMETRY_PORT] = "8080";
		mConfig[CONFIG_SERVER_HTTP_QOS_PORT] = "17502";
		mConfig[CONFIG_STORAGE_PATH] = "storage/";
		mConfig[CONFIG_WWW_STATIC_PATH] = "data/www/static/";
		mConfig[CONFIG_DARKSPORE_INDEX_PAGE_PATH] = "index.html";
		mConfig[CONFIG_TEMPLATE_CREATURE_PATH] = "data/creature_templates.json";
		mConfig[CONFIG_TEMPLATE_CREATURE_PARTS_PATH] = "data/creature_parts_templates.json";
		mConfig[CONFIG_TEST_MOB_HEALTH] = "0";
		mConfig[CONFIG_ENEMY_SCALING] = "true";
		mConfig[CONFIG_TEST_FREE_MANA] = "0";
		mConfig[CONFIG_TEST_ENEMIES_AT_SPAWN] = "0";
		mConfig[CONFIG_AI_MOBS] = "false";
		mConfig[CONFIG_DIRECTOR_SPAWNS] = "true";
		mConfig[CONFIG_LEVEL_OBJECTIVES] = "true";
		mConfig[CONFIG_LEVEL_END] = "true";
		mConfig[CONFIG_SQUAD_DEATH] = "true";
		mConfig[CONFIG_TEST_EXIT_OPEN] = "false";
		mConfig[CONFIG_EXIT_CIRCLE] = "false";
		mConfig[CONFIG_DIRECTOR_ENCOUNTERS] = "true";
		mConfig[CONFIG_DIRECTOR_STATE] = "true";
		mConfig[CONFIG_DIRECTOR_FORCE_MARKERSETS] = "";
		mConfig[CONFIG_ABILITY_UNLOCKS] = "true";
		mConfig[CONFIG_ORB_DROPS] = "true";
		mConfig[CONFIG_RANDOM_SEED] = "0";

		pugi::xml_document document;
		if (auto parse_result = document.load_file(path.c_str())) {
			for (auto& child : document.child("configs")) {
				parse_config_value(child);
			}
		} else {
			GenerateDefault(path);
		}
	}

	const std::string& Config::Get(ConfigKey key) {
		return mConfig[key];
	}

	bool Config::GetBool(ConfigKey key) {
		const auto& str = Get(key);
		if (str == "1") {
			return true;
		} else if (STRCMP_CASE_SENSITIVE(str.c_str(), "true") == 0) {
			return true;
		} else {
			return false;
		}
 	}

	int16_t Config::GetI16(ConfigKey key) {
		return static_cast<int16_t>(std::stol(Get(key), nullptr, 0));
	}

	int32_t Config::GetI32(ConfigKey key) {
		return static_cast<int32_t>(std::stol(Get(key), nullptr, 0));
	}

	int64_t Config::GetI64(ConfigKey key) {
		return static_cast<int64_t>(std::stoll(Get(key), nullptr, 0));
	}

	uint16_t Config::GetU16(ConfigKey key) {
		return static_cast<uint16_t>(std::stoul(Get(key), nullptr, 0));
	}

	uint32_t Config::GetU32(ConfigKey key) {
		return static_cast<uint32_t>(std::stoul(Get(key), nullptr, 0));
	}

	uint64_t Config::GetU64(ConfigKey key) {
		return static_cast<uint64_t>(std::stoull(Get(key), nullptr, 0));
	}

	void Config::Set(ConfigKey key, const std::string& value) {
		mConfig[key] = value;
	}

	void Config::GenerateDefault(const std::string& path) {
		const auto value_to_string = [](ConfigKey value) {
			switch (value) {
				case CONFIG_SKIP_LAUNCHER: return "SKIP_LAUNCHER";
				case CONFIG_VERSION_LOCKED: return "VERSION_LOCKED";
				case CONFIG_SINGLEPLAYER_ONLY: return "SINGLEPLAYER_ONLY";
				case CONFIG_SERVER_HOST: return "SERVER_HOST";
				case CONFIG_SERVER_REDIRECTOR_PORT: return "SERVER_REDIRECTOR_PORT";
				case CONFIG_SERVER_BLAZE_PORT: return "SERVER_BLAZE_PORT";
				case CONFIG_SERVER_PSS_PORT: return "SERVER_PSS_PORT";
				case CONFIG_SERVER_TICK_PORT: return "SERVER_TICK_PORT";
				case CONFIG_SERVER_TELEMETRY_PORT: return "SERVER_TELEMETRY_PORT";
				case CONFIG_SERVER_QOS_PORT: return "SERVER_QOS_PORT";
				case CONFIG_SERVER_HTTP_PORT: return "SERVER_HTTP_PORT";
				case CONFIG_SERVER_HTTP_TELEMETRY_PORT: return "SERVER_HTTP_TELEMETRY_PORT";
				case CONFIG_SERVER_HTTP_QOS_PORT: return "SERVER_HTTP_QOS_PORT";
				case CONFIG_STORAGE_PATH: return "STORAGE_PATH";
				case CONFIG_WWW_STATIC_PATH: return "WWW_STATIC_PATH";
				case CONFIG_DARKSPORE_INDEX_PAGE_PATH: return "DARKSPORE_INDEX_PAGE_PATH";
				case CONFIG_TEMPLATE_CREATURE_PATH: return "TEMPLATE_CREATURE_PATH";
				case CONFIG_TEMPLATE_CREATURE_PARTS_PATH: return "TEMPLATE_CREATURE_PARTS_PATH";
				case CONFIG_TEST_MOB_HEALTH: return "TEST_MOB_HEALTH";
				case CONFIG_ENEMY_SCALING: return "ENEMY_SCALING";
				case CONFIG_TEST_FREE_MANA: return "TEST_FREE_MANA";
				case CONFIG_TEST_ENEMIES_AT_SPAWN: return "TEST_ENEMIES_AT_SPAWN";
				case CONFIG_AI_MOBS: return "AI_MOBS";
				case CONFIG_DIRECTOR_SPAWNS: return "DIRECTOR_SPAWNS";
				case CONFIG_LEVEL_OBJECTIVES: return "LEVEL_OBJECTIVES";
				case CONFIG_LEVEL_END: return "LEVEL_END";
				case CONFIG_SQUAD_DEATH: return "SQUAD_DEATH";
				case CONFIG_TEST_EXIT_OPEN: return "TEST_EXIT_OPEN";
				case CONFIG_EXIT_CIRCLE: return "EXIT_CIRCLE";
				case CONFIG_DIRECTOR_ENCOUNTERS: return "DIRECTOR_ENCOUNTERS";
				case CONFIG_DIRECTOR_STATE: return "DIRECTOR_STATE";
				case CONFIG_DIRECTOR_FORCE_MARKERSETS: return "DIRECTOR_FORCE_MARKERSETS";
				case CONFIG_ABILITY_UNLOCKS: return "ABILITY_UNLOCKS";
				case CONFIG_ORB_DROPS: return "ORB_DROPS";
				case CONFIG_RANDOM_SEED: return "RANDOM_SEED";
				default: return "UNKNOWN";
			}
		};

		pugi::xml_document document;
		if (auto configs = document.append_child("configs")) {
			for (size_t i = 0; i < mConfig.size(); ++i) {
				auto config = configs.append_child("config");
				config.append_attribute("key").set_value(value_to_string(static_cast<ConfigKey>(i)));
				config.append_attribute("value").set_value(mConfig[i].c_str());
			}
		}

		if (document.save_file(path.c_str(), "\t", 1U, pugi::encoding_latin1)) {
			std::cout << "Generated a default config.xml" << std::endl;
		} else {
			std::cout << "Could not generate a default config.xml" << std::endl;
		}
	}
}
