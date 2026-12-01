// Include
#include "game/gameroster.h"

#include <doctest/doctest.h>

using namespace Game;

// GameManager's bookkeeping, with no Instance and no network: the self-check
// campaign-second-mission-is-a-fresh-game drives the real GameManager with offline instances.

TEST_CASE("GameRoster: a game's last player leaving is the signal, earlier ones are not") {
	GameRoster roster;
	roster.AddGame(1);
	roster.Join(1, 100);
	roster.Join(1, 200);
	CHECK(roster.PlayerCount(1) == 2);
	CHECK_FALSE(roster.Leave(1, 100));
	CHECK(roster.HasPlayers(1));
	CHECK_FALSE(roster.WasLeft(1));
	CHECK(roster.Leave(1, 200));
	CHECK_FALSE(roster.HasPlayers(1));
	CHECK(roster.WasLeft(1));
	// Leaving again (a second removePlayer, a logout after it) is not a second signal.
	CHECK_FALSE(roster.Leave(1, 200));
	CHECK_FALSE(roster.Leave(1, 300));
}

TEST_CASE("GameRoster: unknown games and strangers change nothing") {
	GameRoster roster;
	roster.Join(7, 100);
	CHECK_FALSE(roster.Has(7));
	CHECK_FALSE(roster.Leave(7, 100));
	CHECK(roster.GamesOf(100).empty());
	roster.AddGame(1);
	roster.Join(1, 100);
	CHECK_FALSE(roster.Leave(1, 999));
	CHECK(roster.HasPlayers(1));
}

TEST_CASE("GameRoster: two missions in one server run, the first one left before the second is made") {
	GameRoster roster;
	// Mission 1: ResetDedicatedServer makes game 1 with the player in it.
	roster.AddGame(1);
	roster.Join(1, 42);
	CHECK(roster.LeftGames().empty());
	// Cash Out, then removePlayer.
	CHECK(roster.Leave(1, 42));
	// Its client never disconnected: game 1 is still known. Mission 2's ResetDedicatedServer sweeps it.
	REQUIRE(roster.LeftGames() == std::vector<uint32_t> { 1 });
	roster.ForgetGame(1);
	roster.AddGame(2);
	roster.Join(2, 42);
	CHECK_FALSE(roster.Has(1));
	CHECK(roster.LeftGames().empty());
	CHECK(roster.GamesOf(42) == std::vector<uint32_t> { 2 });
	CHECK(roster.Size() == 1);
	// The game being started is never swept with the others.
	roster.AddGame(3);
	roster.Join(3, 43);
	roster.Leave(3, 43);
	CHECK(roster.LeftGames(3).empty());
	CHECK(roster.LeftGames() == std::vector<uint32_t> { 3 });
}

TEST_CASE("GameRoster: a game nobody joined yet is not a left game") {
	// The checks' own games are made without a Blaze player; a sweep must not take them.
	GameRoster roster;
	roster.AddGame(5);
	CHECK_FALSE(roster.HasPlayers(5));
	CHECK_FALSE(roster.WasLeft(5));
	CHECK(roster.LeftGames().empty());
}

TEST_CASE("GameRoster: a logout leaves every game the persona is in") {
	GameRoster roster;
	for (const uint32_t id : { 1u, 2u, 3u }) {
		roster.AddGame(id);
	}
	roster.Join(1, 42);
	roster.Join(3, 42);
	roster.Join(3, 50);
	const auto games = roster.GamesOf(42);
	REQUIRE(games == std::vector<uint32_t> { 1, 3 });
	CHECK(roster.Leave(1, 42));
	CHECK_FALSE(roster.Leave(3, 42));
	CHECK(roster.LeftGames() == std::vector<uint32_t> { 1 });
}

TEST_CASE("GameClose: waits for the client, then the grace, never for a hand-over still to come") {
	const uint64_t at = 1000;
	// Nothing until the close is asked for.
	CHECK_FALSE(GameClose::Ready(false, 0, 999999, 0, false));
	// The client gone: at once.
	CHECK(GameClose::Ready(true, at, at, 0, false));
	// The client still connected: only once the grace is over.
	CHECK_FALSE(GameClose::Ready(true, at, at + GameClose::graceMs - 1, 1, false));
	CHECK(GameClose::Ready(true, at, at + GameClose::graceMs, 1, false));
	// A vote countdown that could still cash out and hand the rewards over: never, even late.
	CHECK_FALSE(GameClose::Ready(true, at, at + 10 * GameClose::graceMs, 1, true));
	CHECK_FALSE(GameClose::Ready(true, at, at, 0, true));
	// Its own grace.
	CHECK(GameClose::Ready(true, at, at + 5, 1, false, 5));
	CHECK(GameClose::graceMs == 10000);
}
