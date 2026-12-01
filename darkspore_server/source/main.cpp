
// Include
#include "main.h"
#include "crashreport.h"
#include "scheduler.h"
#include "version.h"

#include "sporenet/instance.h"
#include "sporenet/storagefile.h"

#include "http/uri.h"

#include "game/config.h"
#include "game/gamemanager.h"
#include "game/noun.h"
#include "game/lootdata.h"
#include "game/lua.h"
#include "game/scriptcheck.h"

#include "utils/functions.h"
#include "utils/net.h"

#include "installer.h"

#include <boost/system/system_error.hpp>

#include <iostream>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <random>
#include <string>
#include <algorithm>
#include <cctype>

/*

127.0.0.1 321915-prodmydb007.spore.rspc-iad.ea.com
127.0.0.1 beta-sn.darkspore.ea.com

*/

// Application
Application* Application::sApplication = nullptr;

bool Application::sVerboseTimestamps = false;
bool Application::sCheckScripts = false;
bool Application::sCheckHeroes = false;
std::string Application::sHeroFilter;

std::string Application::darksporeInstallPath = "../..";
std::string Application::darksporeInstallVersion = "5.3.0.127";

Application::Application() : mIoService(), mSignals(mIoService, SIGINT, SIGTERM) {
	mSignals.async_wait([&](auto, auto) { mIoService.stop(); });
}

Application& Application::InitApp(int argc, char* argv[]) {
	if (!sApplication) {
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--timestamps") == 0 ||
                strcmp(argv[i], "-ts") == 0) {
                sVerboseTimestamps = true;
            } else if (strcmp(argv[i], "--version") == 0 ||
                strcmp(argv[i], "-v") == 0) {
                std::cout << RECAP_VERSION_STRING << std::endl;
                exit(0);
            } else if (strcmp(argv[i], "--check-scripts") == 0) {
                sCheckScripts = true;
            } else if (strcmp(argv[i], "--check-heroes") == 0) {
                sCheckHeroes = true;
                // An optional name part runs only the hero classes that have it.
                if (i + 1 < argc && strncmp(argv[i + 1], "--", 2) != 0) {
                    sHeroFilter = argv[++i];
                }
            } else if (strcmp(argv[i], "--darkspore-path") == 0) {
                i++;
                darksporeInstallPath = std::string(argv[i]);
            } else if (strcmp(argv[i], "--help") == 0 ||
                       strcmp(argv[i], "-h") == 0) {
                std::cout << "Usage: " << argv[0] << " [options]\n";
                std::cout << "Options:\n";
                std::cout << "  --timestamps, -ts    Timestamp log\n";
                std::cout << "  --version, -v        Display server version\n";
                std::cout << "  --check-scripts      Load every ability script, write script-report.txt and exit\n";
                std::cout << "  --help, -h           Shows this help\n";
                exit(0);
            }
        }
        
        sApplication = new Application;
#ifdef _WIN32
		/*
		SetConsoleCtrlHandler([](DWORD) -> BOOL {
			// TODO: proper shutdown when closing
			ExitThread(0);
		}, 1);
		*/
#endif
	}
	return *sApplication;
}

Application& Application::GetApp() {
	return *sApplication;
}

bool Application::OnInit() {
	setlocale(LC_ALL, "C");

#ifdef _WIN32
	AllocConsole();
	(void)freopen("CONOUT$", "w", stdout);
	(void)freopen("CONOUT$", "w", stderr);
	SetConsoleOutputCP(CP_UTF8);
#endif

	std::cout << "Starting recap server v" << RECAP_VERSION_STRING << std::endl;

	// Loading Darkspore version and path
	LoadDarksporeVersionAndPath();

	// Config
	Game::Config::Load("config.xml");

	// The checks roll from std::mt19937's default seed, as they did before the generator was seeded,
	// and leave rand() (the scripts' math.random) unseeded, so their verdicts stay where they are. A
	// played session seeds both with the configured seed, or a new one.
	if (sCheckScripts || sCheckHeroes) {
		// A check saves only into ./storage/check, never into the install (storagefile.h).
		SporeNet::StorageFile::SetCheckMode(true);
		// A check never runs the io service that would hear SIGINT and SIGTERM, so the signal set
		// swallowed them: `timeout` and Ctrl-C could not stop a check run. Back to the defaults.
		boost::system::error_code ignored;
		mSignals.clear(ignored);
		utils::random::seed(std::mt19937::default_seed);
	} else {
		uint32_t seed = 0;
		try {
			if (!Game::Config::Get(Game::CONFIG_RANDOM_SEED).empty()) {
				seed = Game::Config::GetU32(Game::CONFIG_RANDOM_SEED);
			}
		} catch (const std::exception&) {
			std::cout << "RANDOM_SEED is not a number; taking a new seed." << std::endl;
		}
		if (seed == 0) {
			seed = std::random_device{}();
		}
		utils::random::seed_session(seed);
		std::cout << "Random seed: " << seed << " (RANDOM_SEED replays it)" << std::endl;
	}

	// Before the checks too: a check of Lua's AddEvent (game/campaigncheck.cpp) needs its thread, and
	// Instance::AddTask had nothing to run on in a check run.
	mScheduler = std::make_unique<Scheduler>();

	if (sCheckScripts) {
		(void)Game::NounDatabase::Instance();
		Game::GlobalLua::Instance().Initialize();
		Game::LootTables::LoadAtStartup();
		Game::ScriptCheck::WriteReport("script-report.txt");
		// The check's games close their Lua here, not in static destruction (see RemoveAllGames).
		Game::GameManager::RemoveAllGames();
		exit(0);
	}

	if (sCheckHeroes) {
		(void)Game::NounDatabase::Instance();
		Game::GlobalLua::Instance().Initialize();
		Game::ScriptCheck::WriteHeroReport("script-heroes.txt", sHeroFilter);
		Game::GameManager::RemoveAllGames();
		exit(0);
	}

	// SporeNet
	mSporeNet = std::make_unique<SporeNet::Instance>();

	// Game
	mGameAPI = std::make_unique<Game::API>(darksporeInstallVersion);

	const auto host = Game::Config::Get(Game::ConfigKey::CONFIG_SERVER_HOST);
	const auto redirector_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_REDIRECTOR_PORT);
	const auto blaze_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_BLAZE_PORT);
	const auto pss_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_PSS_PORT);
	const auto tick_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_TICK_PORT);
	const auto telemetry_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_TELEMETRY_PORT);
	const auto qos_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_QOS_PORT);
	const auto http_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_HTTP_PORT);
	const auto http_telemetry_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_HTTP_TELEMETRY_PORT);
	const auto http_qos_port = Game::Config::GetU16(Game::ConfigKey::CONFIG_SERVER_HTTP_QOS_PORT);

	const auto ip = utils::net::resolve_ip(host, http_port);

	// A port that is already taken throws here; usually another recap_server is still running.
	try {
		// Blaze
		mRedirectorServer = std::make_unique<Blaze::Server>(mIoService, ip, redirector_port);
		mBlazeServer = std::make_unique<Blaze::Server>(mIoService, ip, blaze_port);

		mPssServer = std::make_unique<Blaze::Server>(mIoService, ip, pss_port);
		mTickServer = std::make_unique<Blaze::Server>(mIoService, ip, tick_port);
		mTelemetryServer = std::make_unique<Blaze::Server>(mIoService, ip, telemetry_port);

		// QoS
		mQosServer = std::make_unique<QoS::Server>(mIoService, ip, qos_port);

		// HTTP
		mHttpServer = std::make_unique<HTTP::Server>(mIoService, ip, http_port);
		mHttpTelemetryServer = std::make_unique<HTTP::Server>(mIoService, ip, http_telemetry_port);
		mHttpQosServer = std::make_unique<HTTP::Server>(mIoService, ip, http_qos_port);
	} catch (const boost::system::system_error& e) {
		std::cout << "Could not open the server ports: " << e.what() << std::endl;
		std::cout << "Is another recap_server already running? Close it and start again." << std::endl;
		return false;
	}

	const auto& router = mHttpServer->get_router();
	mHttpTelemetryServer->set_router(router);
	mHttpQosServer->set_router(router);

	//
	mGameAPI->setup();

	// Preparing the data folder
	std::thread t([this]() {
		if (!darksporeInstallPath.empty())
		{
			Installer::LoadDarksporeData(darksporeInstallPath, darksporeInstallVersion);
		}

		// Load noun files
		(void)Game::NounDatabase::Instance();

		// Load scripts
		Game::GlobalLua::Instance().Initialize();

		// The loot records, preferences and rules (docs/loot.md), once, before any level ends.
		Game::LootTables::LoadAtStartup();
	});
	t.detach();

	return true;
}

int Application::OnExit() {
	// First, while the scheduler still exists: Instance::Stop cancels its tasks there. A game left
	// running (Ctrl-C during a level) would otherwise close its Lua in static destruction.
	Game::GameManager::RemoveAllGames();
	// Then, with no game left to hand one over, the Cash Outs no web API call committed yet (the client
	// left before exitGame, the server stopped at the vote's cash-out screen) go to their accounts
	// (SAVE_REWARDS, docs/loot.md). Not in a check: its accounts are its own.
	if (mSporeNet && !SporeNet::StorageFile::CheckMode()) {
		for (const auto& user : mSporeNet->GetUserManager().GetUsers()) {
			if (user) {
				user->CommitRewardsOnLeave("server exit");
			}
		}
	}
	mGameAPI.reset();
	mRedirectorServer.reset();
	mBlazeServer.reset();
	mHttpServer.reset();
	mQosServer.reset();
	mSporeNet.reset();

	mScheduler->Shutdown();
	mScheduler.reset();
	return 0;
}

void Application::Run() {
	try {
		mIoService.run();
	} catch (std::exception& e) {
		std::cerr << e.what() << std::endl;
	}
}

void Application::LoadDarksporeVersionAndPath()
{
	darksporeInstallPath = std::filesystem::absolute(darksporeInstallPath).string();
	std::string newDarksporeInstallVersion = LoadVersionFromDarksporeInstall();
	if (!newDarksporeInstallVersion.empty()) {
		darksporeInstallVersion = newDarksporeInstallVersion;
	} else {
		darksporeInstallPath = "";
	}

	std::cout << "Darkspore version: " << darksporeInstallVersion << std::endl;
	if (!darksporeInstallPath.empty()) {
		std::cout << "Darkspore install path: " << darksporeInstallPath << std::endl;
	}
}

std::string Application::LoadVersionFromDarksporeInstall()
{
	std::filesystem::path darksporeInstall(darksporeInstallPath);
	std::filesystem::path appended = darksporeInstall / "DarksporeBin" / "version_bin.txt";
	std::ifstream file(appended.string(), std::ios::in | std::ios::binary);
	if (!file) return "";
	std::string version;
	file >> version;
	return version;
}

boost::asio::io_context& Application::get_io_service() {
	return mIoService;
}

Scheduler& Application::GetScheduler() const {
	return *mScheduler;
}

SporeNet::Instance& Application::GetSporeNet() const {
	return *mSporeNet;
}

SporeNet::Instance& Application::GetSporeNetForCheck() {
	if (!mSporeNet) {
		mSporeNet = std::make_unique<SporeNet::Instance>();
	}
	return *mSporeNet;
}

Game::API* Application::get_game_api() const {
	return mGameAPI.get();
}

Blaze::Server* Application::get_redirector_server() const {
	return mRedirectorServer.get();
}

Blaze::Server* Application::get_blaze_server() const {
	return mBlazeServer.get();
}

Blaze::Server* Application::get_pss_server() const {
	return mPssServer.get();
}

Blaze::Server* Application::get_tick_server() const {
	return mTickServer.get();
}

Blaze::Server* Application::get_telemetry_server() const {
	return mTelemetryServer.get();
}

HTTP::Server* Application::get_http_server() const {
	return mHttpServer.get();
}

HTTP::Server* Application::get_http_qos_server() const {
	return mHttpQosServer.get();
}

QoS::Server* Application::get_qos_server() const {
	return mQosServer.get();
}

// main
int main(int argc, char* argv[]) {
	CrashReport::Install();

	Application& app = Application::InitApp(argc, argv);
	if (!app.OnInit()) {
		app.OnExit();
		return 1;
	}

	app.Run();
	return app.OnExit();
}
