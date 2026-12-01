
#ifndef _RAKNET_CLIENT_HEADER
#define _RAKNET_CLIENT_HEADER

// Include
#include "predefined.h"
#include "types.h"

#include "game/heroaction.h"
#include "game/requestsyncs.h"

#include <RakPeerInterface.h>
#include <memory>
#include <optional>

enum class GameState : uint32_t {
	Invalid = 0xFFFFFFFF,
	Start = 0,

	Boot = Start,			// 0x00
	Login,					// 0x01
	Spaceship,				// 0x02
	Editor,					// 0x03
	LevelEditor,			// 0x04
	PreDungeon,				// 0x05
	Dungeon,				// 0x06
	Observer,				// 0x07
	Cinematic,				// 0x08
	Spectator,				// 0x09
	Replay,					// 0x0A
	ChainVoting,			// 0x0B
	ChainCashOut,			// 0x0C
	GameOver,				// 0x0D
	Quit,					// 0x0E
	ArenaLobby,				// 0x0F
	ArenaRoundResults,		// 0x10
	JuggernautLobby,		// 0x11
	JuggernautResults,		// 0x12
	KillRaceLobby,			// 0x13
	KillRaceResults,		// 0x14

	Count					// 0x15
};

// RakNet
namespace RakNet {
	// A request the client sent before it would predict it: a basic while the swing before it was still
	// going or cooling down (a held button asks again before the swing ends), an active or a squad ability
	// while the hero was busy. It waits and is answered when the hero is free (Server::AnswerPendingIfReady).
	// abilityId: what it casts, taken when it came (the player's basic then).
	struct PendingBasicAttack {
		ActionCommandData command {};
		uint64_t expiresAt = 0;
		uint32_t abilityId = 0;
	};

	// A hero's touch of an obelisk that came from out of its ability's range. It waits until the hero has
	// walked there (Server::UpdatePendingInteraction).
	struct PendingInteraction {
		ActionCommandData command {};
		uint32_t targetId = 0;
		uint32_t predictedId = 0;
		// Server time (ms) at which it is answered wherever the hero is.
		uint64_t answerAt = 0;
	};

	class Client {
		public:
			Client(Server& server, const SystemAddress& systemAddress);

			uint8_t GetId() const;

			const Game::PlayerPtr& GetPlayer() const;

			GameStateData& GetGameStateData();
			const GameStateData& GetGameStateData() const;

			GameState GetGameState() const;
			bool SetGameState(GameState newState);

			SporeNet::UserPtr GetUser() const;
			void SetUser(const SporeNet::UserPtr& user);

			// The hero's own abilities share one slot, as the client's queued request does (0x1438a4c);
			// a squad ability has its own (0x1438ac0).
			const std::optional<PendingBasicAttack>& GetPendingBasicAttack(bool squad = false) const;
			void SetPendingBasicAttack(std::optional<PendingBasicAttack> pending, bool squad = false);

			// The last request answered with type 1, until its commit or its release (game/heroaction.h).
			const std::optional<Game::HeroAction::BusyWindow>& GetBusyWindow() const;
			void SetBusyWindow(std::optional<Game::HeroAction::BusyWindow> window);

			// The syncs of this client's requests answered lately (type 1, type 8), to know a retry and a
			// request sent twice (Server::HandleActionCommand).
			Game::RequestSyncs& GetRequestSyncs() { return mRequestSyncs; }

		private:
			// Client To Server
			

		private:
			Server& mServer;

			SporeNet::UserPtr mUser;
			Game::PlayerPtr mPlayer;

			SystemAddress mSystemAddress;

			uint64_t mLastPing;

			uint8_t mId;

			GameStateData mGameStateData;

			GameState mGameState = GameState::Invalid;

			std::optional<PendingBasicAttack> mPendingBasicAttack;
			std::optional<PendingBasicAttack> mPendingSquadRequest;
			std::optional<PendingInteraction> mPendingInteraction;
			std::optional<Game::HeroAction::BusyWindow> mBusyWindow;
			Game::RequestSyncs mRequestSyncs;

			friend class Server;
	};

	using ClientPtr = std::shared_ptr<Client>;
}

#endif
