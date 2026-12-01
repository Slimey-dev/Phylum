#ifndef _GAME_GAME_ROSTER_HEADER
#define _GAME_GAME_ROSTER_HEADER

// Include
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <vector>

// Game
namespace Game {
	// GameRoster
	// Who Blaze has put in which game, as the Blaze/HTTP thread sees it (docs/campaign.md, "When a game
	// goes"): ResetDedicatedServer and JoinGame put a persona in; removePlayer, a logout and a new login
	// take it out. GameManager keeps one next to its games; it holds no Instance, so the unit tests use it
	// alone. Not thread-safe: only the Blaze/HTTP thread (one io_context) touches it.
	class GameRoster {
		public:
			void AddGame(uint32_t id);
			void ForgetGame(uint32_t id);
			bool Has(uint32_t id) const;

			// The persona is in the game (nothing for a game the roster does not know).
			void Join(uint32_t id, int64_t persona);
			// Takes the persona out. True when that left a known game with no player: its last one left.
			bool Leave(uint32_t id, int64_t persona);

			bool HasPlayers(uint32_t id) const;
			size_t PlayerCount(uint32_t id) const;
			// The games the persona is in, in id order.
			std::vector<uint32_t> GamesOf(int64_t persona) const;
			// A game someone joined and every player has since left (a game nobody joined yet is not: a
			// check's own games, which no Blaze player is ever put in).
			bool WasLeft(uint32_t id) const;
			// Every game WasLeft gives, in id order, but `except`.
			std::vector<uint32_t> LeftGames(std::optional<uint32_t> except = std::nullopt) const;
			size_t Size() const { return mGames.size(); }

		private:
			struct Entry {
				std::set<int64_t> players;
				bool joined = false;
			};
			std::map<uint32_t, Entry> mGames;
	};

	// GameClose
	// When a game whose last player left may be removed, as its own thread sees it each turn (the server
	// loop, raknet/server.cpp). Not before the close is asked for; never while a vote countdown could still
	// cash out and hand the chain's rewards over (a sweep or a joinGame that removes it sooner has that
	// client cash out as it stops, Server::HandOverBeforeClose); then as soon as its client has
	// disconnected (nothing more can come from it, a Cash Out [02] included), or once the grace has passed
	// with the client still connected (RakNet never times one out here: SetTimeoutTime 0xFFFFFFFF).
	namespace GameClose {
		// How long an empty game waits for its client to disconnect. A Phylum choice, not a value from the
		// game: in every saved log the client's RakNet disconnect follows its removePlayer within
		// milliseconds, so the wait only matters for a client that crashed or hangs.
		constexpr uint64_t graceMs = 10000;

		bool Ready(bool requested, uint64_t requestedAtMs, uint64_t nowMs, size_t clients, bool handOverCouldCome,
			uint64_t grace = graceMs);
	}
}

#endif
