
#ifndef _GAME_GAME_MANAGER_HEADER
#define _GAME_GAME_MANAGER_HEADER

// Include
#include "instance.h"

#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <memory>

// RakNet
namespace RakNet { class Server; }

// Game
namespace Game {
	// GameManager
	class GameManager {
		public:
			// Game
			static InstancePtr CreateGame();
			static void RemoveGame(uint32_t id);
			// Before exit, while the scheduler still runs: a game left in sGames closes its Lua in static
			// destruction, after sol2's static names are gone, which reads freed memory.
			static void RemoveAllGames();

			static InstancePtr GetGame(uint32_t id);
			static void StartGame(uint32_t id);

			// Matchmaking
			static Matchmaking& StartMatchmaking();

		private:
			static std::map<uint32_t, InstancePtr> sGames;
			static std::map<std::string, Matchmaking> sMatchmaking;
	};
}

#endif
