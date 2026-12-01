#ifndef _GAME_GAME_MANAGER_HEADER
#define _GAME_GAME_MANAGER_HEADER

// Include
#include "instance.h"
#include "gameroster.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <map>
#include <memory>
#include <optional>

// RakNet
namespace RakNet { class Server; }

// Game
namespace Game {
	// GameManager
	// The games, on the Blaze/HTTP thread (one io_context): every function here but PostCloseReady runs
	// there, or in a check's own thread with no network. A game's own thread never removes one (Stop
	// joins it).
	class GameManager {
		public:
			// Game
			static InstancePtr CreateGame();
			static void RemoveGame(uint32_t id);
			// Before exit, while the scheduler still runs: a game left in sGames closes its Lua in static
			// destruction, after sol2's static names are gone, which reads freed memory.
			static void RemoveAllGames();

			static InstancePtr GetGame(uint32_t id);
			// Starts the game's server. False only with GAME_START_CHECK on, when its RakNet port could not be
			// opened: the log says why and the game is removed (true for an unknown id, as before).
			static bool StartGame(uint32_t id);

			// Who is in a game (game/gameroster.h, docs/campaign.md "When a game goes"). With
			// GAME_REMOVE_WHEN_EMPTY off these only keep the roster: the games behave as before.
			// ResetDedicatedServer: a new game with the persona in it, after every game all players have left is
			// removed (the second line of defence for the game port).
			static InstancePtr CreateGameFor(int64_t personaId);
			// JoinGame: the game, the persona now in it, or null when there is none. A game every player has left
			// is removed instead and gives null, as a game that is gone does.
			static InstancePtr JoinGame(uint32_t id, int64_t personaId);
			// removePlayer: the persona leaves the game (with GAME_REMOVE_WHEN_EMPTY on the Instance forgets it
			// on the game's thread). Its last player gone, the game is removed at once when it has no running
			// server, else once its client disconnects (Server::UpdateClose).
			static void RemovePlayer(uint32_t id, int64_t personaId);
			// A logout (Blaze or web API) or a new login (GAME_REMOVE_WHEN_EMPTY on only; off, nothing): the user
			// leaves every game it is in and has no game.
			static void LeaveAllGames(const SporeNet::UserPtr& user, std::string_view why);
			// Removes every game all its players have left, but `except`. Gives how many went.
			static size_t RemoveLeftGames(std::string_view why, std::optional<uint32_t> except = std::nullopt);

			// From a game's own thread: it may go now (Server::UpdateClose). Runs OnCloseReady on the
			// Blaze/HTTP thread (boost::asio::post), or hands it to the check's poster.
			static void PostCloseReady(uint32_t id);
			// On the Blaze/HTTP thread: removes the game if still no player is in it.
			static void OnCloseReady(uint32_t id);

			// For the checks: where PostCloseReady's work goes (none: the io_context), the roster, the count.
			static void SetPosterForCheck(std::function<void(std::function<void()>)> poster);
			static const GameRoster& GetRosterForCheck() { return sRoster; }
			static size_t GameCountForCheck() { return sGames.size(); }
			// The games that would open (or hold) this UDP port: the one a client reaches there is among them.
			static std::vector<uint32_t> GamesOnPortForCheck(uint16_t port);

			// GAME_REMOVE_WHEN_EMPTY.
			static bool RemoveWhenEmpty();

			// Matchmaking
			static Matchmaking& StartMatchmaking();

		private:
			static void CloseEmptyGame(uint32_t id, std::string_view why);

			static std::map<uint32_t, InstancePtr> sGames;
			static std::map<std::string, Matchmaking> sMatchmaking;
			static GameRoster sRoster;
			static std::function<void(std::function<void()>)> sPoster;
	};
}

#endif
