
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
			} else if (name == "INTERACT_REACH") {
				mConfig[CONFIG_INTERACT_REACH] = value;
			} else if (name == "DIRECTOR_ENCOUNTERS") {
				mConfig[CONFIG_DIRECTOR_ENCOUNTERS] = value;
			} else if (name == "DIRECTOR_STATE") {
				mConfig[CONFIG_DIRECTOR_STATE] = value;
			} else if (name == "MARKERSET_CLIENT_ROLL") {
				mConfig[CONFIG_MARKERSET_CLIENT_ROLL] = value;
			} else if (name == "LEVEL_DESTRUCTIBLES") {
				mConfig[CONFIG_LEVEL_DESTRUCTIBLES] = value;
			} else if (name == "LEVEL_BREAKABLES") {
				mConfig[CONFIG_LEVEL_BREAKABLES] = value;
			} else if (name == "OVERDRIVE") {
				mConfig[CONFIG_OVERDRIVE] = value;
			} else if (name == "OVERDRIVE_UNLOCKED") {
				mConfig[CONFIG_OVERDRIVE_UNLOCKED] = value;
			} else if (name == "CATALYST_GATE") {
				mConfig[CONFIG_CATALYST_GATE] = value;
			} else if (name == "DEATH_ANIMATION_RESEND") {
				mConfig[CONFIG_DEATH_ANIMATION_RESEND] = value;
			} else if (name == "HORDE_EVERY_LEVEL") {
				mConfig[CONFIG_HORDE_EVERY_LEVEL] = value;
			} else if (name == "LEVEL_TUNNELS") {
				mConfig[CONFIG_LEVEL_TUNNELS] = value;
			} else if (name == "LATE_SCRIPT_FUNCTIONS") {
				mConfig[CONFIG_LATE_SCRIPT_FUNCTIONS] = value;
			} else if (name == "GRAVITY_PULL") {
				mConfig[CONFIG_GRAVITY_PULL] = value;
			} else if (name == "DIRECTOR_FORCE_MARKERSETS") {
				mConfig[CONFIG_DIRECTOR_FORCE_MARKERSETS] = value;
			} else if (name == "ABILITY_UNLOCKS") {
				mConfig[CONFIG_ABILITY_UNLOCKS] = value;
			} else if (name == "ORB_DROPS") {
				mConfig[CONFIG_ORB_DROPS] = value;
			} else if (name == "RANDOM_SEED") {
				mConfig[CONFIG_RANDOM_SEED] = value;
			} else if (name == "HERO_WALK") {
				mConfig[CONFIG_HERO_WALK] = value;
			} else if (name == "HERO_PURSUIT_WALK") {
				mConfig[CONFIG_HERO_PURSUIT_WALK] = value;
			} else if (name == "HERO_MESH_MOVES") {
				mConfig[CONFIG_HERO_MESH_MOVES] = value;
			} else if (name == "HERO_POSITION_ENFORCE") {
				mConfig[CONFIG_HERO_POSITION_ENFORCE] = value;
			} else if (name == "HERO_VELOCITY") {
				mConfig[CONFIG_HERO_VELOCITY] = value;
			} else if (name == "NPC_DOOR_CUT") {
				mConfig[CONFIG_NPC_DOOR_CUT] = value;
			} else if (name == "HERO_MOVE_REPLAN") {
				mConfig[CONFIG_HERO_MOVE_REPLAN] = value;
			} else if (name == "HERO_WALK_WITHOUT_MESH") {
				mConfig[CONFIG_HERO_WALK_WITHOUT_MESH] = value;
			} else if (name == "CHAIN_CONTINUE") {
				mConfig[CONFIG_CHAIN_CONTINUE] = value;
			} else if (name == "CHAIN_UNLIMITED") {
				mConfig[CONFIG_CHAIN_UNLIMITED] = value;
			} else if (name == "CHAIN_ACROSS_TIERS") {
				mConfig[CONFIG_CHAIN_ACROSS_TIERS] = value;
			} else if (name == "CHAIN_VOTE_TIMEOUT") {
				mConfig[CONFIG_CHAIN_VOTE_TIMEOUT] = value;
			} else if (name == "CHAIN_VOTE_SECONDS") {
				mConfig[CONFIG_CHAIN_VOTE_SECONDS] = value;
			} else if (name == "CHAIN_DEPLOY_TIMEOUT") {
				mConfig[CONFIG_CHAIN_DEPLOY_TIMEOUT] = value;
			} else if (name == "LOOT_PACKAGE_PATH") {
				mConfig[CONFIG_LOOT_PACKAGE_PATH] = value;
			} else if (name == "LOOT_REWARDS") {
				mConfig[CONFIG_LOOT_REWARDS] = value;
			} else if (name == "SAVE_REWARDS") {
				mConfig[CONFIG_SAVE_REWARDS] = value;
			} else if (name == "LOOT_DROPS") {
				mConfig[CONFIG_LOOT_DROPS] = value;
			} else if (name == "GAME_REMOVE_WHEN_EMPTY") {
				mConfig[CONFIG_GAME_REMOVE_WHEN_EMPTY] = value;
			} else if (name == "GAME_START_CHECK") {
				mConfig[CONFIG_GAME_START_CHECK] = value;
			} else if (name == "SAVE_PROGRESSION") {
				mConfig[CONFIG_SAVE_PROGRESSION] = value;
			} else if (name == "PRE_RUN_VOTE_FROM_LEVEL") {
				mConfig[CONFIG_PRE_RUN_VOTE_FROM_LEVEL] = value;
			} else if (name == "SAVE_PROGRESSION_AT_LEAVE") {
				mConfig[CONFIG_SAVE_PROGRESSION_AT_LEAVE] = value;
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
		mConfig[CONFIG_INTERACT_REACH] = "true";
		mConfig[CONFIG_DIRECTOR_ENCOUNTERS] = "true";
		mConfig[CONFIG_DIRECTOR_STATE] = "true";
		mConfig[CONFIG_DIRECTOR_FORCE_MARKERSETS] = "";
		mConfig[CONFIG_ABILITY_UNLOCKS] = "true";
		mConfig[CONFIG_ORB_DROPS] = "true";
		mConfig[CONFIG_RANDOM_SEED] = "0";
		mConfig[CONFIG_HERO_WALK] = "true";
		mConfig[CONFIG_HERO_PURSUIT_WALK] = "true";
		mConfig[CONFIG_HERO_MESH_MOVES] = "true";
		mConfig[CONFIG_HERO_POSITION_ENFORCE] = "false";
		mConfig[CONFIG_HERO_VELOCITY] = "true";
		mConfig[CONFIG_NPC_DOOR_CUT] = "true";
		mConfig[CONFIG_HERO_MOVE_REPLAN] = "true";
		mConfig[CONFIG_HERO_WALK_WITHOUT_MESH] = "false";
		mConfig[CONFIG_CHAIN_DEPLOY_TIMEOUT] = "false";
		mConfig[CONFIG_CHAIN_VOTE_SECONDS] = "150";
		mConfig[CONFIG_CHAIN_VOTE_TIMEOUT] = "true";
		mConfig[CONFIG_CHAIN_ACROSS_TIERS] = "false";
		mConfig[CONFIG_CHAIN_UNLIMITED] = "true";
		mConfig[CONFIG_CHAIN_CONTINUE] = "false";
		mConfig[CONFIG_LOOT_PACKAGE_PATH] = "data/../../../Data/AssetData_Binary.package";
		mConfig[CONFIG_LOOT_REWARDS] = "true";
		mConfig[CONFIG_SAVE_REWARDS] = "true";
		mConfig[CONFIG_LOOT_DROPS] = "true";
		// Off restores the stale game: removePlayer leaves the Instance running on the game port (the next
		// mission joins it only with GAME_START_CHECK off too; both off is the old behaviour exactly).
		mConfig[CONFIG_GAME_REMOVE_WHEN_EMPTY] = "true";
		// Off restores the silent RakNet Startup failure.
		mConfig[CONFIG_GAME_START_CHECK] = "true";
		// false: chain_progression is never raised, as before (docs/loot.md).
		mConfig[CONFIG_SAVE_PROGRESSION] = "true";
		// false: the vote before a run keeps base4's 1-1 leader preload and VO with CHAIN_CONTINUE off (docs/campaign.md).
		mConfig[CONFIG_PRE_RUN_VOTE_FROM_LEVEL] = "true";
		mConfig[CONFIG_MARKERSET_CLIENT_ROLL] = "true";
		mConfig[CONFIG_LEVEL_DESTRUCTIBLES] = "true";
		mConfig[CONFIG_LEVEL_BREAKABLES] = "true";
		mConfig[CONFIG_OVERDRIVE] = "true";
		mConfig[CONFIG_OVERDRIVE_UNLOCKED] = "false";
		mConfig[CONFIG_CATALYST_GATE] = "true";
		mConfig[CONFIG_DEATH_ANIMATION_RESEND] = "true";
		// false: each level's first variant seed whatever it draws, so 11 levels after 1-1 have no horde, as before.
		mConfig[CONFIG_HORDE_EVERY_LEVEL] = "true";
		// false: a tunnel's trigger does nothing, as before.
		mConfig[CONFIG_LEVEL_TUNNELS] = "true";
		mConfig[CONFIG_LATE_SCRIPT_FUNCTIONS] = "true";
		mConfig[CONFIG_GRAVITY_PULL] = "false";
		// false: a quit after a won level loses that level's progression, as before; only a Game Over keeps it.
		mConfig[CONFIG_SAVE_PROGRESSION_AT_LEAVE] = "true";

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
				case CONFIG_INTERACT_REACH: return "INTERACT_REACH";
				case CONFIG_DIRECTOR_ENCOUNTERS: return "DIRECTOR_ENCOUNTERS";
				case CONFIG_DIRECTOR_STATE: return "DIRECTOR_STATE";
				case CONFIG_DIRECTOR_FORCE_MARKERSETS: return "DIRECTOR_FORCE_MARKERSETS";
				case CONFIG_ABILITY_UNLOCKS: return "ABILITY_UNLOCKS";
				case CONFIG_ORB_DROPS: return "ORB_DROPS";
				case CONFIG_RANDOM_SEED: return "RANDOM_SEED";
				case CONFIG_HERO_WALK: return "HERO_WALK";
				case CONFIG_HERO_PURSUIT_WALK: return "HERO_PURSUIT_WALK";
				case CONFIG_HERO_MESH_MOVES: return "HERO_MESH_MOVES";
				case CONFIG_HERO_POSITION_ENFORCE: return "HERO_POSITION_ENFORCE";
				case CONFIG_HERO_VELOCITY: return "HERO_VELOCITY";
				case CONFIG_NPC_DOOR_CUT: return "NPC_DOOR_CUT";
				case CONFIG_HERO_MOVE_REPLAN: return "HERO_MOVE_REPLAN";
				case CONFIG_HERO_WALK_WITHOUT_MESH: return "HERO_WALK_WITHOUT_MESH";
				case CONFIG_CHAIN_DEPLOY_TIMEOUT: return "CHAIN_DEPLOY_TIMEOUT";
				case CONFIG_CHAIN_VOTE_SECONDS: return "CHAIN_VOTE_SECONDS";
				case CONFIG_CHAIN_VOTE_TIMEOUT: return "CHAIN_VOTE_TIMEOUT";
				case CONFIG_CHAIN_ACROSS_TIERS: return "CHAIN_ACROSS_TIERS";
				case CONFIG_CHAIN_UNLIMITED: return "CHAIN_UNLIMITED";
				case CONFIG_CHAIN_CONTINUE: return "CHAIN_CONTINUE";
				case CONFIG_LOOT_PACKAGE_PATH: return "LOOT_PACKAGE_PATH";
				case CONFIG_LOOT_REWARDS: return "LOOT_REWARDS";
				case CONFIG_SAVE_REWARDS: return "SAVE_REWARDS";
				case CONFIG_LOOT_DROPS: return "LOOT_DROPS";
				case CONFIG_GAME_REMOVE_WHEN_EMPTY: return "GAME_REMOVE_WHEN_EMPTY";
				case CONFIG_GAME_START_CHECK: return "GAME_START_CHECK";
				case CONFIG_SAVE_PROGRESSION: return "SAVE_PROGRESSION";
				case CONFIG_PRE_RUN_VOTE_FROM_LEVEL: return "PRE_RUN_VOTE_FROM_LEVEL";
				case CONFIG_MARKERSET_CLIENT_ROLL: return "MARKERSET_CLIENT_ROLL";
				case CONFIG_LEVEL_DESTRUCTIBLES: return "LEVEL_DESTRUCTIBLES";
				case CONFIG_LEVEL_BREAKABLES: return "LEVEL_BREAKABLES";
				case CONFIG_OVERDRIVE: return "OVERDRIVE";
				case CONFIG_OVERDRIVE_UNLOCKED: return "OVERDRIVE_UNLOCKED";
				case CONFIG_CATALYST_GATE: return "CATALYST_GATE";
				case CONFIG_DEATH_ANIMATION_RESEND: return "DEATH_ANIMATION_RESEND";
				case CONFIG_HORDE_EVERY_LEVEL: return "HORDE_EVERY_LEVEL";
				case CONFIG_LEVEL_TUNNELS: return "LEVEL_TUNNELS";
				case CONFIG_LATE_SCRIPT_FUNCTIONS: return "LATE_SCRIPT_FUNCTIONS";
				case CONFIG_GRAVITY_PULL: return "GRAVITY_PULL";
				case CONFIG_SAVE_PROGRESSION_AT_LEAVE: return "SAVE_PROGRESSION_AT_LEAVE";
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
