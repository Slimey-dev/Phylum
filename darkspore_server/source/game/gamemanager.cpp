
// Include
#include "gamemanager.h"
#include "config.h"
#include "raknet/server.h"

#include "main.h"
#include "sporenet/user.h"
#include "utils/functions.h"

#include <boost/asio/post.hpp>

#include <format>
#include <iostream>

// Game
namespace Game {
	// GameManager
	std::map<uint32_t, InstancePtr> GameManager::sGames;
	std::map<std::string, Matchmaking> GameManager::sMatchmaking;
	GameRoster GameManager::sRoster;
	std::function<void(std::function<void()>)> GameManager::sPoster;

	InstancePtr GameManager::CreateGame() {
		// Never reused, so a new game cannot take the id of one the client was told is destroyed.
		static uint32_t nextId = 1;
		const uint32_t id = nextId++;

		auto game = Instance::Create(id);
		sGames[game->GetId()] = game;
		sRoster.AddGame(game->GetId());
		return game;
	}

	void GameManager::RemoveGame(uint32_t id) {
		sRoster.ForgetGame(id);
		auto it = sGames.find(id);
		if (it != sGames.end()) {
			// Stopped here, not when the last pointer goes: its server holds the game port until it
			// stops, and the next game cannot start without it. Never call this from the game's own thread.
			it->second->Stop();
			sGames.erase(it);
		}
	}

	void GameManager::RemoveAllGames() {
		while (!sGames.empty()) {
			RemoveGame(sGames.begin()->first);
		}
	}

	InstancePtr GameManager::GetGame(uint32_t id) {
		auto it = sGames.find(id);
		return (it != sGames.end()) ? it->second : nullptr;
	}

	bool GameManager::StartGame(uint32_t id) {
		auto game = GetGame(id);
		if (!game) {
			// Game doesn't exist.
			return true;
		}

		// The port this game opens may only be held by a game every player has left (ResetDedicatedServer
		// removed those a moment ago; this covers one left in between).
		if (RemoveWhenEmpty()) {
			RemoveLeftGames(std::format("game {} opens its port", id), id);
		}
		if (game->Start()) {
			return true;
		}

		// Only with GAME_START_CHECK on (Server::start has logged the RakNet failure): name our own holder,
		// so the log tells a stale game of this server from another program.
		const auto port = game->GetPort();
		std::string holders;
		for (const auto& [otherId, other] : sGames) {
			if (otherId != id && other && other->IsServing() && other->GetPort() == port) {
				holders += std::format(" game {} ({} player(s))", otherId, sRoster.PlayerCount(otherId));
			}
		}
		std::cout << std::format("GameManager: game {} could not open UDP port {}; held by{}; its creation fails and it is removed",
			id, port, holders.empty() ? " no game of this server (another program, or a socket error)" : holders) << std::endl;
		RemoveGame(id);
		return false;
	}

	bool GameManager::RemoveWhenEmpty() {
		return Config::GetBool(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY);
	}

	InstancePtr GameManager::CreateGameFor(int64_t personaId) {
		if (RemoveWhenEmpty()) {
			RemoveLeftGames("a new game is made");
		}
		auto game = CreateGame();
		sRoster.Join(game->GetId(), personaId);
		return game;
	}

	InstancePtr GameManager::JoinGame(uint32_t id, int64_t personaId) {
		auto game = GetGame(id);
		if (!game) {
			return nullptr;
		}
		if (RemoveWhenEmpty() && sRoster.WasLeft(id)) {
			// The client sends joinGame at login (GID 1, its account's current_game_id, which the server
			// always writes as 1: game/api.cpp; in every saved log, with no game made yet). A game every player
			// left is over: it goes now (a countdown that could still cash its client out does so as it
			// stops, Server::HandOverBeforeClose), and the client gets what it gets for a game that does not
			// exist: no answer, as on the first login after a server start.
			std::cout << std::format("GameManager: joinGame of game {}, which every player has left: the game is removed and the join refused", id)
				<< std::endl;
			RemoveGame(id);
			return nullptr;
		}
		sRoster.Join(id, personaId);
		return game;
	}

	void GameManager::RemovePlayer(uint32_t id, int64_t personaId) {
		if (const auto game = GetGame(id)) {
			// SAVE_PROGRESSION_AT_LEAVE: the levels the player's run won, kept before it goes (and before the
			// logout's commit that follows a removePlayer).
			game->KeepProgressionAtLeave(personaId);
			if (RemoveWhenEmpty()) {
				// Not on this thread while the game's own walks its players every turn (UpdateDirector,
				// UpdateOrbs, ...): a crashed client's game is still fully live at the next login.
				game->RemovePlayerOnItsThread(personaId);
			} else {
				game->RemovePlayer(personaId);
			}
		}
		const bool last = sRoster.Leave(id, personaId);
		if (last && RemoveWhenEmpty()) {
			CloseEmptyGame(id, "its last player left");
		}
	}

	void GameManager::LeaveAllGames(const SporeNet::UserPtr& user, std::string_view why) {
		if (!user || !RemoveWhenEmpty()) {
			return;
		}
		const auto personaId = user->get_id();
		for (const auto id : sRoster.GamesOf(personaId)) {
			std::cout << std::format("GameManager: player {} leaves game {} ({})", personaId, id, why) << std::endl;
			RemovePlayer(id, personaId);
		}
		user->set_game(nullptr);
	}

	size_t GameManager::RemoveLeftGames(std::string_view why, std::optional<uint32_t> except) {
		const auto ids = sRoster.LeftGames(except);
		for (const auto id : ids) {
			// A countdown that could still cash its client out is not waited for: the client cashes out as the
			// game stops (Server::HandOverBeforeClose), so the port is free now and the rewards still go.
			std::cout << std::format("GameManager: game {} has no player left; removed now ({})", id, why) << std::endl;
			RemoveGame(id);
		}
		return ids.size();
	}

	void GameManager::CloseEmptyGame(uint32_t id, std::string_view why) {
		const auto game = GetGame(id);
		if (!game) {
			sRoster.ForgetGame(id);
			return;
		}
		// A running server is left to finish with its client (Server::UpdateClose): a Cash Out it has not
		// read yet, the vote countdown's hand-over, Shutdown's last packets. Without one nothing can come.
		if (game->RequestClose(utils::get_milliseconds())) {
			std::cout << std::format("GameManager: game {} has no player ({}); it goes once its client disconnects", id, why) << std::endl;
			return;
		}
		std::cout << std::format("GameManager: game {} has no player ({}) and no running server; removed now", id, why) << std::endl;
		RemoveGame(id);
	}

	void GameManager::PostCloseReady(uint32_t id) {
		auto work = [id] { OnCloseReady(id); };
		if (sPoster) {
			sPoster(std::move(work));
			return;
		}
		boost::asio::post(GetApp().get_io_service(), std::move(work));
	}

	void GameManager::OnCloseReady(uint32_t id) {
		if (!RemoveWhenEmpty() || !sGames.contains(id) || !sRoster.WasLeft(id)) {
			return;
		}
		std::cout << std::format("GameManager: game {} removed (no player left, its client is done)", id) << std::endl;
		RemoveGame(id);
	}

	void GameManager::SetPosterForCheck(std::function<void(std::function<void()>)> poster) {
		sPoster = std::move(poster);
	}

	std::vector<uint32_t> GameManager::GamesOnPortForCheck(uint16_t port) {
		std::vector<uint32_t> ids;
		for (const auto& [id, game] : sGames) {
			if (game && game->GetPort() == port) {
				ids.push_back(id);
			}
		}
		return ids;
	}

	Matchmaking& GameManager::StartMatchmaking() {
		return sMatchmaking["test"];
	}
}
