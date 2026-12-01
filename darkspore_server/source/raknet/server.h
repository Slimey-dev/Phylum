
#ifndef _RAKNET_SERVER_HEADER
#define _RAKNET_SERVER_HEADER

// #define PACKET_LOGGING

// Include
#include "netreport.h"
#include "predefined.h"
#include "types.h"
#include "client.h"

#include "game/catalyst.h"
#include "game/modifiermanager.h"
#include "game/objectivepackets.h"

#include "blaze/types.h"

#ifdef PACKET_LOGGING
#	include <PacketLogger.h>
#endif

#define __BITSTREAM_NATIVE_END
#include <BitStream.h>

#include <atomic>
#include <cstdint>
#include <thread>
#include <mutex>
#include <vector>
#include <map>

#include "game/votetimer.h"
#include <set>
#include <array>
#include <queue>
#include <functional>
#include <string_view>

// RakNet
namespace RakNet {
	// Packet
	/*namespace PacketID {
		constexpr MessageID HelloPlayerRequest = 0x7F;
		constexpr MessageID HelloPlayer = 0x80;
		constexpr MessageID ReconnectPlayer = 0x81;
		constexpr MessageID Connected = 0x82;
		constexpr MessageID Goodbye = 0x83;
		constexpr MessageID PlayerJoined = 0x84;
		constexpr MessageID PartyMergeComplete = 0x85;
		constexpr MessageID PlayerDeparted = 0x86;
		constexpr MessageID VoteKickStarted = 0x87;
		constexpr MessageID PlayerStatusUpdate = 0x88;
		constexpr MessageID GameAborted = 0x89;
		constexpr MessageID GameState = 0x8A;
		constexpr MessageID DirectorState = 0x8B;
		constexpr MessageID ObjectCreate = 0x8C;
		constexpr MessageID ObjectUpdate = 0x8D;
		constexpr MessageID ObjectDelete = 0x8E;
		constexpr MessageID ObjectJump = 0x8F;
		constexpr MessageID ObjectTeleport = 0x90;
		constexpr MessageID ObjectPlayerMove = 0x91;
		constexpr MessageID ForcePhysicsUpdate = 0x92;
		constexpr MessageID PhysicsChanged = 0x93;
		constexpr MessageID LocomotionDataUpdate = 0x94;
		constexpr MessageID LocomotionDataUnreliableUpdate = 0x95;
		constexpr MessageID AttributeDataUpdate = 0x96;
		constexpr MessageID CombatantDataUpdate = 0x97;
		constexpr MessageID InteractableDataUpdate = 0x98;
		constexpr MessageID AgentBlackboardUpdate = 0x99;
		constexpr MessageID LootDataUpdate = 0x9A;
		constexpr MessageID ServerEvent = 0x9B;
		constexpr MessageID ActionCommandMsgs = 0x9C;
		constexpr MessageID PlayerDamage = 0x9E;
		constexpr MessageID LootSpawned = 0x9F;
		constexpr MessageID LootAcquired = 0xA0;
		constexpr MessageID LabsPlayerUpdate = 0xA1;
		constexpr MessageID ModifierCreated = 0xA2;
		constexpr MessageID ModifierUpdated = 0xA3;
		constexpr MessageID ModifierDeleted = 0xA4;
		constexpr MessageID SetAnimationState = 0xA5;
		constexpr MessageID SetObjectGfxState = 0xA6;
		constexpr MessageID PlayerCharacterDeploy = 0xA7;
		constexpr MessageID ActionCommandResponse = 0xA8;
		constexpr MessageID ChainVoteMsgs = 0xA9;
		constexpr MessageID ChainLevelResultsMsgs = 0xAA;
		constexpr MessageID ChainCashOutMsgs = 0xAB;
		constexpr MessageID ChainPlayerMsgs = 0xAC;
		constexpr MessageID ChainGameMsgs = 0xAD;
		constexpr MessageID ChainGameOverMsgs = 0xAE;
		constexpr MessageID QuickGameMsgs = 0xAF;
		constexpr MessageID GamePrepareForStart = 0xB0;
		constexpr MessageID GameStart = 0xB1;
		constexpr MessageID CheatMessageDontUseInReleaseButDontChangeTheIndexOfTheMessagesBelowInCaseWeAreRunningOnADevServer = 0xB2;
		constexpr MessageID ArenaPlayerMsgs = 0xB3;
		constexpr MessageID ArenaLobbyMsgs = 0xB4;
		constexpr MessageID ArenaGameMsgs = 0xB5;
		constexpr MessageID ArenaResultsMsgs = 0xB6;
		constexpr MessageID ObjectivesInitForLevel = 0xB7;
		constexpr MessageID ObjectiveUpdated = 0xB8;
		constexpr MessageID ObjectivesComplete = 0xB9;
		constexpr MessageID CombatEvent = 0xBA;
		constexpr MessageID JuggernautPlayerMsgs = 0xBB;
		constexpr MessageID JuggernautLobbyMsgs = 0xBC;
		constexpr MessageID JuggernautGameMsgs = 0xBD;
		constexpr MessageID JuggernautResultsMsgs = 0xBE;
		constexpr MessageID ReloadLevel = 0xBF;
		constexpr MessageID GravityForceUpdate = 0xC0;
		constexpr MessageID CooldownUpdate = 0xC1;
		constexpr MessageID CrystalDragMessage = 0xC2;
		constexpr MessageID CrystalMessage = 0xC3;
		constexpr MessageID KillRacePlayerMsgs = 0xC4;
		constexpr MessageID KillRaceLobbyMsgs = 0xC5;
		constexpr MessageID KillRaceGameMsgs = 0xC6;
		constexpr MessageID KillRaceResultsMsgs = 0xC7;
		constexpr MessageID TutorialGameMsgs = 0xC8;
		constexpr MessageID CinematicMsgs = 0xC9;
		constexpr MessageID ObjectiveAdd = 0xCA;
		constexpr MessageID LootDropMessage = 0xCB;
		constexpr MessageID DebugPing = 0xCC;
	}*/

	//
	struct CrystalData {
		uint32_t slot = 0;
		uint32_t unk = 0;
		uint32_t color = 0;
		uint32_t level = 0;
	};

	// How the level's one-shot state goes: what is sent once and never again (ChainGame, the objective
	// list and its medals, DirectorState, the chain vote and cash-out, a hero's deploy, an object's create
	// and delete, a graphics state, a door opening, the DebugPing the server's state changes wait on), so
	// that one lost datagram left the client stuck (RakNet 3.902 reports no loss of an unreliable send). Ordered on
	// channel 0 with ActionCommandResponse, so these keep their order among themselves: a create before
	// the deploy, DirectorState's boss or the delete that names its object, ObjectivesComplete before
	// ChainGame 0. Against the unreliable packets nothing changes while nothing is lost: RakNet sends
	// reliable and unreliable alike from one queue in send order (ReliabilityLayer::Update). After a loss
	// an unreliable packet sent later can arrive before the resend; one about an object the client does
	// not have yet is dropped there (INFERRED from the handlers' object lookups, e.g. 0x5392f0), as all of
	// them were while a lost create was never sent again, and the periodic ones (GameState, the 0x95
	// partial goals, ObjectUpdate, ObjectiveUpdated) are sent again with the next change.
	constexpr PacketReliability StateReliability = RELIABLE_ORDERED;

	// Server
	class Server {
		public:
			Server(Game::Instance& game);
			~Server();

			// Starts the game's thread on the port. With GAME_START_CHECK on it waits for RakNet's Startup and
			// gives whether the port opened (false: the log says so and the thread has ended). Off: true at
			// once, as before.
			bool start(uint16_t port);
			void stop();
			bool is_running();
			// Whether the RakNet socket is open and the loop runs (any thread).
			bool IsServing() const { return mServing.load(); }
			// A check's offline client (ConnectOffline) stands in for a running server.
			bool IsOffline() const { return mOffline; }

			// The game's last player left (GameManager on the Blaze/HTTP thread, docs/campaign.md "When a game
			// goes"): from now on UpdateClose tells GameManager once the game may go.
			void RequestClose(uint64_t nowMs);
			bool CloseRequested() const { return mCloseRequested.load(); }
			// Each loop turn (and by the checks, offline): once a close was asked for and GameClose::Ready
			// (no vote countdown that could still hand rewards over; the client gone, or the grace over), it
			// posts GameManager::OnCloseReady to the Blaze/HTTP thread, once. Gives whether it did now.
			bool UpdateClose(uint64_t nowMs);
			// Whether a running vote countdown could still cash a connected client out and hand its chain's
			// rewards over (the between-levels countdown with CHAIN_CONTINUE and CHAIN_VOTE_TIMEOUT on).
			bool HandOverCouldStillCome() const;
			// When a game whose close was asked for stops anyway before such a countdown ended (a new mission's
			// sweep, a joinGame of it, the server's exit): each such client cashes out now, as the countdown
			// would at 0, so the chain's rewards still reach its account. On the game's thread (the loop's last
			// turn), or the check's for an offline server (stop). Gives how many cashed out.
			size_t HandOverBeforeClose();
			// Check-only, offline: the offline client disconnects, as ID_DISCONNECTION_NOTIFICATION removes one.
			void DisconnectOfflineForCheck();

			void run_one();

			void add_task(std::function<void(void)> task);
			// Check-only, offline: runs the queued server tasks now, as the server loop does each turn.
			void RunTasksForCheck();
			// Check-only, offline (StartOffline): a packet from the offline client, its bytes after the id,
			// handled as run_one would (PlayerStatusUpdate, ChainPlayerMsgs, DebugPing).
			void HandleOfflinePacket(PacketID packet, const std::vector<uint8_t>& bytes);
			void add_client_task(uint8_t id, PacketID packet);

			Game::Instance& GetGame();

			ClientPtr GetClient(uint8_t id) const;
			// ChainPlayerMsgs subtype 4: the client in its cash-out state asks for the data.
			void OnCashOutRequest(const ClientPtr& client);
			// The vote's Cash Out (ChainPlayerMsgs [02], or a refused Continue): 0xA9 2 takes the client to
			// its cash-out state.
			void CashOut(const ClientPtr& client);
			// A chain move (Instance::BeginNextLevel): the per-level state of every client (held requests,
			// the busy window, request syncs) and of the server (the vote's countdown, the cash-out sent).
			void EndLevel();
			// While on, nothing is sent: the world of the level just won is torn down after the client
			// unloaded it (0x4e6670). Turning it off gives how many packets were held back.
			size_t SetMutedForLevelChange(bool muted);
			// Each loop turn (and by the checks, offline): the vote countdowns' resends and their ends.
			void UpdateVotes(uint64_t nowMs);
			// Whether the server keeps a vote's countdown (resends subtype 1, acts at 0): after a won level
			// only with CHAIN_CONTINUE, before a run only with CHAIN_DEPLOY_TIMEOUT. Otherwise the client
			// counts down alone from the one subtype 1 it was sent, as before (base4).
			bool VoteTimerActive(Game::VoteKind kind) const;
			// Whether the client is still in that vote. Before a run the real client stays in Spaceship
			// (OnNewIncomingConnection sets it; the DebugPing answer there changes only the state it reports).
			bool VoteStillOpen(const ClientPtr& client, Game::VoteKind kind) const;

		private:
			void ParseRakNetPackets(Packet* packet, uint8_t packetType);
			void ParseSporeNetPackets(Packet* packet, uint8_t packetType);

			ClientPtr AddClient(Packet* packet);
			void RemoveClient(Packet* packet);
			void RemoveClientAt(const SystemAddress& address);
			ClientPtr GetClient(Packet* packet) const;

			const auto& GetClients() const { return mClients; }

			// reliability: how RakNet sends it. Unreliable unless a lost packet would leave the client stuck
			// (ActionCommandResponse, StateReliability).
			void Send(BitStream& stream, const ClientPtr& client, PacketReliability reliability = UNRELIABLE);

			// Connects one client with no network and reports what would be sent to it, for checks.
			using PacketObserver = std::function<void(std::string_view)>;
			void ConnectOffline(const SporeNet::UserPtr& user, PacketObserver observer);
			// With it, each packet's bytes after its id (Instance::ObservePacketBytes).
			using PacketBytesObserver = std::function<void(uint8_t packetId, const std::vector<uint8_t>& bytes)>;
			// With it, each packet's bytes and whether it goes reliably (Instance::ObservePacketReliability).
			using PacketReliabilityObserver = std::function<void(uint8_t packetId, const std::vector<uint8_t>& bytes, bool reliable)>;
			void SendBroadcast(BitStream& stream);
			
			// RakNet
			void OnNewIncomingConnection(Packet* packet);

			// SporeNet
			void OnHelloPlayerRequest(const ClientPtr& client);
			void OnPlayerStatusUpdate(const ClientPtr& client);
			void OnActionCommandMsgs(const ClientPtr& client);
			// What OnActionCommandMsgs does with a command it has read. abilityId: a request's ability in
			// place of the player's (the checks drive one with no deck, Instance::DriveActionCommand).
			void HandleActionCommand(const ClientPtr& client, const Game::ObjectPtr& object, ActionCommandData command, uint32_t abilityId);
			void UseCharacterAbility(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint64_t expiresAt = 0);
			// A request for the hero's own ability (type 7): held, sent on a pursuit, refused or accepted.
			void AnswerAbilityRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t abilityId, uint64_t expiresAt);
			// A request for a squad ability (type 6): held while the hero is busy, refused or accepted.
			void AnswerSquadRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t abilityId, uint64_t expiresAt);
			// The type-1 reply to an accepted request, which the client's prediction of it takes its step,
			// busy window and cooldown from (game/heroaction.h); returns what the cast is told.
			Game::HeroAction::CastRequest AcceptRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command,
				uint32_t abilityId, int32_t rank, uint32_t cooldownMs, bool manual);
			// squad: the squad ability's slot, not the hero's own (the client keeps one of each, 0x4df800).
			void HoldBasicAttack(const ClientPtr& client, const ActionCommandData& command, uint32_t abilityId, uint64_t expiresAt, const std::string& cause,
				bool squad = false);
			void RejectRequest(const ClientPtr& client, uint8_t sequence, uint32_t objectId, const std::string& cause);
			void RejectPendingBasicAttack(const ClientPtr& client, bool squad = false);
			// Answers a held request once the hero is free and it can be paid for, drops one that is out of
			// date; false while it still waits.
			bool AnswerPendingIfReady(const ClientPtr& client, bool squad);
			void UpdatePendingBasicAttacks();
			// An obelisk's touch from out of reach: kept until the hero is there. False when it can be answered now.
			bool HoldInteraction(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t targetId,
				uint32_t predictedId);
			void UpdatePendingInteraction(const ClientPtr& client);
			void RejectPendingInteraction(const ClientPtr& client, const std::string& cause);
			void ReportNet();
			// The cast of an accepted request let go of the hero: type 4, and its busy window ends.
			void ReleaseHeroRequest(const ClientPtr& client, uint32_t objectId, uint8_t sync, const std::string& cause);
			// A pickup or a touch (types 9 and 11), which the client predicts as a request with predictedId
			// (PickUpCrystal, the object's interactable ability), and its answer.
			void AnswerInteraction(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t targetId,
				uint32_t predictedId);
			// ACTION lines in the Lua trace (script-live.txt): every command and every answer to it.
			void TraceAction(const std::string& line);
			// What a request of the player's own hero does to its walk (Game::HeroWalker::OnRequest), or, released,
			// what a held one does once the server lets it go (Game::HeroWalker::OnReleased).
			void OnHeroRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t abilityId,
				bool stale, bool released = false);
			void OnChainPlayerMsgs(const ClientPtr& client);
			void OnCrystalDragMessage(const ClientPtr& client);
			void OnLootDropMessage(const ClientPtr& client);
			void OnDebugPing(const ClientPtr& client);

			void PrepareGameStart(const ClientPtr& client, uint8_t unknown, uint32_t squadId);

			// Packet commands
			void SendHelloPlayer(const ClientPtr& client);
			void SendReconnectPlayer(const ClientPtr& client, GameState gameState);
			void SendConnected(const ClientPtr& client);
			void SendPlayerJoined(const ClientPtr& client);
			void SendPlayerDeparted(const ClientPtr& client);
			void SendPlayerStatusUpdate(const ClientPtr& client, uint8_t playerState);
			void SendGameState(const ClientPtr& client, const GameStateData& data);
			void SendGameState();
			void SendPlayerCharacterDeploy(const ClientPtr& client, const Game::PlayerPtr& player, uint32_t creatureIndex);
			void SendLabsPlayerUpdate(const ClientPtr& client, const Game::PlayerPtr& player);

			void SendObjectCreate(const ClientPtr& client, const Game::ObjectPtr& object);
			void SendObjectUpdate(const ClientPtr& client, const Game::ObjectPtr& object, PacketReliability reliability = UNRELIABLE);
			void SendObjectDelete(const ClientPtr& client, const Game::ObjectPtr& object);
			void SendObjectDelete(const ClientPtr& client, const std::vector<Game::ObjectPtr>& objects);

			void SendActionCancel(const ClientPtr& client, uint8_t value, uint32_t otherValue);

			void SendActionCommandResponse(const ClientPtr& client, uint8_t type);
			// Answers a cast with "pursue": the client walks the hero to its target, then sends the cast again.
			void SendActionReject(const ClientPtr& client, uint8_t sequence, uint32_t objectId);
			void SendActionPursuit(const ClientPtr& client, uint8_t sequence, uint32_t objectId);
			void SendActionAccepted(const ClientPtr& client, const Game::HeroAction::Accepted& reply);
			void SendActionRelease(const ClientPtr& client, uint8_t sequence);
			void SendObjectJump(
				const ClientPtr& client, const Game::ObjectPtr& object, const glm::vec3& destination, const glm::vec3& direction,
				float speed, float minJumpHeight, float maxJumpHeight, float rangeToHitMaxJumpHeight
			);
			void SendObjectTeleport(const ClientPtr& client, const Game::ObjectPtr& object, const glm::vec3& position, const glm::quat& orientation);
			void SendObjectPlayerMove(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Locomotion& locomotionData);
			void SendForcePhysicsUpdate(const ClientPtr& client, const Game::ObjectPtr& object);
			void SendPhysicsChanged(const ClientPtr& client, const Game::ObjectPtr& object, bool hasCollision);
			void SendLocomotionDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Locomotion& locomotionData);
			// A move the server gives an object, sent so that the player's own hero takes it too
			// (the client drops ObjectPlayerMove for the local hero, 0x5393d0).
			void SendLocomotionMove(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Locomotion& locomotionData);
			void SendLocomotionDataUnreliableUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const glm::vec3& position);
			void SendAttributeDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Attributes& attributes);
			void SendCombatantDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::CombatantData& combatantData);
			void SendInteractableDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::InteractableData& interactableData);
			void SendAgentBlackboardUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::AgentBlackboard& agentBlackboard);
			void SendLootDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::LootData& lootData);
			void SendCooldownUpdate(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t id, uint64_t start, uint32_t duration);
			void SendServerEvent(const ClientPtr& client, const Game::ServerEventBase& serverEvent);
			void SendActionCommandMessages(const ClientPtr& client, const Game::PlayerPtr& player);
			void SendCombatEvent(const ClientPtr& client, const Game::CombatEvent& combatEvent);
			void SendModifierCreated(const ClientPtr& client, const Game::ObjectPtr& object, const Game::ModifierInstance& modifier);
			void SendModifierUpdated(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t modifierId, uint64_t timestamp, uint32_t stackCount, bool bind);
			void SendModifierDeleted(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t modifierId);
			void SendAnimationState(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t state, uint64_t timestamp, bool overlay, float scale, uint32_t gate);
			void SendObjectGfxState(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t state, uint64_t timestamp);
			void SendGamePrepareForStart(const ClientPtr& client);
			void SendGameStart(const ClientPtr& client);
			void SendArenaGameMessages(const ClientPtr& client);
			void SendChainVoteMessages(const ClientPtr& client, uint8_t value);
			void SendChainCashOutMessages(const ClientPtr& client, uint8_t value);
			// The objective packets, with the bytes game/objectivepackets.h builds from the client's readers.
			void SendObjectivesInitForLevel(const ClientPtr& client, const std::vector<Game::ObjectiveRecord>& records);
			void SendObjectiveUpdate(const ClientPtr& client, const Game::ObjectiveUpdate& update);
			void SendObjectivesComplete(const ClientPtr& client, const std::vector<Game::ObjectiveRecord>& records, const Game::MedalCounts& medals);
			void SendObjectiveAdd(const ClientPtr& client, const Game::ObjectiveRecord& record);
			// payload is Game::EncodeDirectorState's: the field mask and the fields it names.
			void SendDirectorState(const ClientPtr& client, const std::vector<uint8_t>& payload);
			void SendPartyMergeComplete(const ClientPtr& client);
			void SendReloadLevel(const ClientPtr& client);
			void SendCrystalMessage(const ClientPtr& client, uint8_t moveType, uint32_t slot, uint32_t newSlot, const Game::Catalyst& catalyst);

			// subtype 0 fades the client from a level to the spaceship (Dungeon handler 0x451040); any
			// other is drained there.
			void SendQuickGame(const ClientPtr& client, uint8_t subtype = 1);
			void SendChainGame(const ClientPtr& client, uint8_t state);
			void SendJuggernautGame(const ClientPtr& client);
			void SendKillRaceGame(const ClientPtr& client);
			void SendCinematic(const ClientPtr& client);
			void SendTutorial(const ClientPtr& client);

			void SendDebugPing(const ClientPtr& client);

			void SendTestPacket(const ClientPtr& client, MessageID id, const std::vector<uint8_t>& data);

		private:
			Game::Instance& mGame;

			std::map<SystemAddress, ClientPtr> mClients;
			PacketObserver mPacketObserver;
			PacketBytesObserver mPacketBytesObserver;
			PacketReliabilityObserver mPacketReliabilityObserver;
			// The "[NET]" line a minute per client, from RakNet's statistics (receipts are not requested).
			NetReport mNetReport;

			// Each client's chain vote countdown (game/votetimer.h), on the game clock.
			std::map<uint8_t, Game::VoteTimer> mVoteTimers;
			bool mMuted = false;
			size_t mMutedPackets = 0;
			// The clients that got the cash-out data since they last chose to cash out (sent once).
			std::set<uint8_t> mCashOutSent;

			// Thread
			std::thread mThread;
			std::mutex mMutex;

			// Task queue
			std::queue<std::function<void(void)>> mTasks;
			std::mutex mTaskMutex;

			// Misc
#ifdef PACKET_LOGGING
			PacketLogger mLogger;
#endif

			BitStream mInStream;

			RakPeerInterface* mSelf = nullptr;

			bool mRunning = true;

			// The game's close (RequestClose, UpdateClose).
			std::atomic<bool> mServing { false };
			std::atomic<bool> mCloseRequested { false };
			std::atomic<uint64_t> mCloseRequestedAt { 0 };
			bool mCloseReported = false;
			bool mOffline = false;

			friend class Game::Instance;
	};
}

#endif
