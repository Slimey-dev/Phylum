
// Include
#include "server.h"

#include "crashreport.h"

#include "sporenet/instance.h"
#include "sporenet/user.h"
#include "sporenet/creature.h"

#include "utils/functions.h"

#include "game/instance.h"
#include "game/herowalker.h"
#include "game/heropositioncheck.h"
#include "game/actionevents.h"
#include "game/objectmanager.h"
#include "game/markersetroll.h"
#include "game/serverevent.h"
#include "game/catalyst.h"
#include "game/config.h"
#include "game/directorstate.h"
#include "game/gamemanager.h"
#include "game/gameroster.h"

#include <glm/gtx/euler_angles.hpp>

#include <MessageIdentifiers.h>
#include <RakSleep.h>
#include <RakNetTypes.h>
#include <RakNetworkFactory.h>
#include <BitStream.h>
#include <GetTime.h>
#include <RakNetStatistics.h>

#include <time.h>
#include <chrono>
#include <future>
#include <iomanip>
#include <iostream>
#include <algorithm>
#include <tuple>
#include <array>
#include <cstring>

// TODO: Use broadcast to send packets instead of loops

/*
	Objective list (will describe how to use later)
		FinishLevelQuickly
		DontUseHealthObelisks
		DoDamageOften
		EnemyHealthRegen
		TouchAllObelisks
		DefeatAllMonsters
		HugeDamage
		LootCrystals
		DestroyAllDestructables
		StayAlive
		PlayerHealthDrain
		NoSlowing
		DefeatSameType
*/

/*
	graphics states
		dead
		fired
		unblocked
		slide_in
		boss_1
		acunit_large_interactable_start
		fired_1
		fired_2
		fired_3

	animation states
		obelisk_activate
		cast_treeoflife
		pickup
		ctd_boss_tc_minion_drop_in
		lf_shroomtempest_basic_a
		lf_shroomtempest_basic_b
*/

// TEMPORARY VARIABLES, TESTING ONLY!
static bool teleportMovement = false;

// RakNet
namespace RakNet {
	// Debug
	void WriteDebugData(RakNet::BitStream& stream, size_t length) {
		constexpr std::array<uint8_t, 8> bytes { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF };
		constexpr size_t bytesMask = bytes.size() - 1;
		for (size_t i = 0; i < length; ++i) {
			Write<uint8_t>(stream, bytes[i & bytesMask]);
		}
	}

	void PrintDebugStream(RakNet::BitStream& stream) {
		auto bytes = bits_to_bytes(stream.GetNumberOfUnreadBits());
		auto bytesMinusOne = bytes - 1;

		uint8_t value;
		for (uint32_t i = 0; i < bytes; ++i) {
			stream.Read<uint8_t>(value);
			std::cout << "0x" << std::hex << (int)value << std::dec;
			if (i != bytesMinusOne) {
				std::cout << ", ";
			}
		}

		std::cout << std::endl;
	}

	enum GType : uint8_t {
		Unknown = 0,
		Tutorial,				// 0x01
		Chain,					// 0x02
		Arena,					// 0x03
		KillRace,				// 0x04
		Juggernaut,				// 0x05
		QuickPlay,				// 0x06
		DirectEntry				// 0x07
	};

	enum GState : uint32_t {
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

	// Server
	Server::Server(Game::Instance& game) : mGame(game) {
		// Nothing?
	}

	Server::~Server() {
		stop();
	}

	bool Server::start(uint16_t port) {
		// GAME_START_CHECK: the thread tells this caller whether RakNet opened the port. Before, a failed
		// Startup returned in silence (RakPeer's IsPortInUse pre-check prints only in _DEBUG builds), and the
		// client then connected to whatever held the port: today, the last game's Instance.
		const bool startCheck = Game::Config::GetBool(Game::ConfigKey::CONFIG_GAME_START_CHECK);
		auto startup = std::make_shared<std::promise<bool>>();
		auto started = startup->get_future();
		mThread = std::thread([this, port, startCheck, startup] {
			CrashReport::GuardThread();
			// The game's rolls happen on this thread. Its own stream keeps one game from rolling the
			// same crits, damage and catalysts as the game before it.
			utils::random::use_new_stream();
			mSelf = RakNetworkFactory::GetRakPeerInterface();
			// mSelf->SetTimeoutTime(30000, UNASSIGNED_SYSTEM_ADDRESS);
			mSelf->SetTimeoutTime(0xFFFFFFFF, UNASSIGNED_SYSTEM_ADDRESS);
#ifdef PACKET_LOGGING
			mSelf->AttachPlugin(&mLogger);
#endif

			// Set before Startup: RakNet answers requests as soon as its socket is open, and with
			// the limit still at 0 it tells the client the server is full. The client does not
			// retry after that and waits on the loading screen for good.
			mSelf->SetMaximumIncomingConnections(4);

			auto socketDescriptor = SocketDescriptor(port, nullptr);
			if (!mSelf->Startup(4, 10, &socketDescriptor, 1)) {
				if (startCheck) {
					// RakPeer::Startup also fails on a socket it cannot create or bind, or on its own 127.0.0.1
					// send test, not only on a port in use: the line names both.
					std::cout << "RakNet: Startup failed on UDP port " << port << " for game " << mGame.GetId()
						<< " (the port is in use by another game or program, or a socket error). This game has no server and its client cannot join it."
						<< std::endl;
					RakNetworkFactory::DestroyRakPeerInterface(mSelf);
					mSelf = nullptr;
					startup->set_value(false);
				}
				return;
			}
			mServing = true;
			if (startCheck) {
				startup->set_value(true);
			}
			mSelf->SetOccasionalPing(true);
			// mSelf->SetUnreliableTimeout(1000);
			mSelf->SetUnreliableTimeout(0);

			std::unique_lock<std::mutex> taskUniqueLock(mTaskMutex, std::defer_lock);
			while (is_running()) {
				taskUniqueLock.lock();
				while (!mTasks.empty()) {
					mTasks.front()();
					mTasks.pop();
				}
				taskUniqueLock.unlock();

				if (mGame.ServerUpdate()) {
					run_one();
				}
				UpdatePendingBasicAttacks();
				UpdateVotes(mGame.GetTime());
				UpdateClose(utils::get_milliseconds());
				mGame.RefreshProgressionAtLeave();
				ReportNet();

				if (mGame.Update()) {
					// Loop clients instead of using broadcasting to get separate client data
					const auto& gameStateData = mGame.GetStateData();
					for (const auto& [_, client] : mClients) {
						auto& clientGameStateData = client->GetGameStateData();
						clientGameStateData.var = gameStateData.var;
						clientGameStateData.type = gameStateData.type;

						SendGameState(client, clientGameStateData);
					}
				}

				RakSleep(1);
			}

			// A game its last player left, removed while a between-levels countdown could still cash its
			// client out (a sweep or a joinGame did not wait for it): the countdown's Cash Out now.
			HandOverBeforeClose();
			mServing = false;
			// Blocks up to 300 ms so what is still queued (the cash-out block, the disconnection) goes out.
			mSelf->Shutdown(300);
			RakNetworkFactory::DestroyRakPeerInterface(mSelf);
		});

		if (!startCheck) {
			return true;
		}
		// Startup binds a socket and starts RakNet's own thread: milliseconds.
		if (started.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
			std::cout << "RakNet: Startup on UDP port " << port << " for game " << mGame.GetId() << " has not answered in 5 s; going on" << std::endl;
			return true;
		}
		try {
			return started.get();
		} catch (const std::future_error&) {
			return true;
		}
	}

	void Server::stop() {
		bool wasRunning = false;
		{
			std::lock_guard<std::mutex> lock(mMutex);
			wasRunning = mRunning;
			mRunning = false;
		}

		if (mThread.joinable()) {
			// The loop's last turn (HandOverBeforeClose) runs on the game's thread before it ends.
			mThread.join();
		} else if (wasRunning && mOffline) {
			// A check's offline server has no thread: the check's own thread is the game's.
			HandOverBeforeClose();
		}
	}

	bool Server::is_running() {
		std::lock_guard<std::mutex> lock(mMutex);
		return mRunning;
	}

	void Server::run_one() {
		const auto GetPacketIdentifier = [this]() -> MessageID {
			uint8_t message;
			if (mInStream.GetData()) {
				mInStream.Read<uint8_t>(message);
				if (message == ID_TIMESTAMP) {
					constexpr auto timestampSize = sizeof(MessageID) + sizeof(RakNetTime);
					RakAssert((mInStream.GetNumberOfUnreadBits() >> 3) > timestampSize);

					mInStream.IgnoreBytes(timestampSize - 1);
					mInStream.Read<uint8_t>(message);
				}
			} else {
				message = 0xFF;
			}
			return message;
		};

		for (Packet* packet = mSelf->Receive(); packet; mSelf->DeallocatePacket(packet), packet = mSelf->Receive()) {
			mInStream = BitStream(packet->data, packet->bitSize >> 3, false);

			uint8_t packetType = GetPacketIdentifier();
			if (packetType < ID_USER_PACKET_ENUM) {
				ParseRakNetPackets(packet, packetType);
			} else {
				ParseSporeNetPackets(packet, packetType);
			}
		}

		mInStream.Reset();
	}

	void Server::add_task(std::function<void(void)> task) {
		std::lock_guard<std::mutex> lock(mTaskMutex);
		mTasks.push(std::move(task));
	}

	void Server::RunTasksForCheck() {
		std::queue<std::function<void(void)>> tasks;
		{
			std::lock_guard<std::mutex> lock(mTaskMutex);
			std::swap(tasks, mTasks);
		}
		while (!tasks.empty()) {
			tasks.front()();
			tasks.pop();
		}
	}

	void Server::HandleOfflinePacket(PacketID packet, const std::vector<uint8_t>& bytes) {
		const auto client = GetClient(uint8_t { 0 });
		if (!client || !mPacketObserver) {
			return;
		}
		std::vector<unsigned char> data(bytes.begin(), bytes.end());
		mInStream = BitStream(data.data(), static_cast<unsigned int>(data.size()), true);
		switch (packet) {
			case PacketID::PlayerStatusUpdate: OnPlayerStatusUpdate(client); break;
			case PacketID::ChainPlayerMsgs: OnChainPlayerMsgs(client); break;
			case PacketID::DebugPing: OnDebugPing(client); break;
			default: break;
		}
		mInStream.Reset();
	}

	void Server::add_client_task(uint8_t id, PacketID packet) {
		std::lock_guard<std::mutex> lock(mTaskMutex);
		mTasks.push([this, id, packet] {
			const auto& client = mClients.begin()->second;
			if (!client) {
				return;
			}

			const auto& player = client->GetPlayer();
			if (!player) {
				return;
			}

			// DEBUG //
			static bool collisionTest = false;
			///////////

			switch (packet) {
				case PacketID::ReloadLevel:
					SendReloadLevel(client);
					break;

				case PacketID::PhysicsChanged:
					SendPhysicsChanged(client, player->GetDeployedCharacterObject(), collisionTest);
					collisionTest = !collisionTest;
					break;

				case PacketID::ServerEvent: {
					/*
						Client event ids (quotes = voiceover, parenthesis = text)
							0x6a72be7d (This ability requires a target.)
							0x566c721b "Overdrive not charged"
							0x4995368f - PlayerReady
							0x502a2d7e (when rolling for loot)
							0x53b598f9 - PlayerCashOut
							0x57ccfce5 (Teleporters are deactivated in the presence of Darkspore.)
							0x615f3861 - drop loot for player at textValue index?
							0x62c30464 - PlayerDeath
							0x46c0bc39 (Switching is unavailable.)
							0x414b80b8 - PlayerFreed
							0x459e0873 - PlayerLeftGame
							0x38c1d4be (Invalid target area.)
							0x38571612 (Cannot switch to a hero that has perished.)
							0x28e9b8ec "Warning, final hero"
							0x0bedbf7f "Ally reconnected"
							0x17162dc8 (Insufficient power.)
							0x1d42121d - HordeIncoming (Horde incoming!)
							0x71e2bc36 - PlayerUnlockedSecondCreature (Enemies of the same type as your hero will deal DOUBLE damage with their attacks.)
							0x6ea4091e (when picking up a catalyst?)
							0x6f8812d2 - PlayerTrapped
							0xa717f30b something with lootInstanceId
							0x8d5ab239 - PlayerEnteredTunnel
							0x72b1fc37 - HealthLow
							0x865593d9
							0x8047eaf4 (Horde defeated!)
							0xa5f61911 (That ability is not ready.)
							0xa2bc2e34 (Hero switching is on cooldown.)
							0xe7be61b3 - PlayerExitedTunnel
							0xf7da68a5 - GameOver
							0xd55fa389 "Power reserves low"
							0xad451342 - OverdriveReady
							0xd30b856c "Ally disconnected
							0xbe855f87 (Squad ability is unavailable. That squad member has perished.)
					*/
					break;
				}

				case PacketID::LabsPlayerUpdate: {
					player->SetUpdateBits(
						labsPlayerBits::CharacterMask |
						labsPlayerBits::CrystalMask |
						labsPlayerBits::PlayerBits
					);

					SendLabsPlayerUpdate(client, player);
					player->ResetUpdateBits();
					break;
				}

				case PacketID::ObjectCreate: {
					auto playerObject = player->GetCharacterObject(0);
					if (playerObject) {
						// mGame.DropLoot();
						mGame.DropCatalyst();
					}

					break;
				}

				case PacketID::ObjectUpdate: {
					auto playerObject = player->GetCharacterObject(0);
					if (playerObject) {
						playerObject->SetScale(2);
						// objectData.mLinearVelocity = glm::vec3(5.f, 5.f, 5.f);
						SendObjectUpdate(client, playerObject);
					}

					break;
				}

				case PacketID::DebugPing: {
					SendDebugPing(client);
					break;
				}

				default:
					teleportMovement = !teleportMovement;
					break;
			}
		});
	}

	Game::Instance& Server::GetGame() {
		return mGame;
	}

	void Server::ParseRakNetPackets(Packet* packet, uint8_t packetType) {
		switch (packetType) {
			case ID_DISCONNECTION_NOTIFICATION: {
				RemoveClient(packet);
				std::cout << "ID_DISCONNECTION_NOTIFICATION from " << packet->systemAddress.ToString(true) << std::endl;
				break;
			}

			case ID_NEW_INCOMING_CONNECTION: {
				OnNewIncomingConnection(packet);
				break;
			}

			case ID_CONNECTION_REQUEST: {
				std::cout << "Trying to connect to RakNet" << std::endl;
				break;
			}

			case ID_INCOMPATIBLE_PROTOCOL_VERSION: {
				std::cout << "ID_INCOMPATIBLE_PROTOCOL_VERSION" << std::endl;
				break;
			}

			case ID_CONNECTION_LOST: {
				// TODO: try to reconnect?
				RemoveClient(packet);
				std::cout << "ID_CONNECTION_LOST from " << packet->systemAddress.ToString(true) << std::endl;
				break;
			}

			// Nothing is sent with a receipt any more (NetReport): a RELIABLE_*_WITH_ACK_RECEIPT send would
			// be answered here.
			case ID_SND_RECEIPT_ACKED:
			case ID_SND_RECEIPT_LOSS: {
				break;
			}

			default: {
				std::cout << "Unhandled RakNet packet: " << (int)packetType << std::endl;
				break;
			}
		}
	}

	void Server::ParseSporeNetPackets(Packet* packet, uint8_t packetType) {
		auto client = GetClient(packet);
		if (!client) {
			// Drop connection?
			return;
		}
#if 1 // logging
		std::cout << std::endl << "--- packet: " << (int)packetType << ", length: " << (packet->bitSize >> 3) << " gotten from raknet ---" << std::endl << std::endl;
		std::cout << std::format("Recieved packet '{}', length: 0x{:02X}", to_string(static_cast<PacketID>(packetType)), packet->bitSize >> 3) << std::endl;
#endif
		switch (static_cast<PacketID>(packetType)) {
			case PacketID::HelloPlayerRequest: {
				OnHelloPlayerRequest(client);
				break;
			}

			case PacketID::PlayerStatusUpdate: {
				OnPlayerStatusUpdate(client);
				break;
			}

			case PacketID::ActionCommandMsgs: {
				OnActionCommandMsgs(client);
				break;
			}

			case PacketID::ChainPlayerMsgs: {
				OnChainPlayerMsgs(client);
				break;
			}

			case PacketID::CrystalDragMessage: {
				OnCrystalDragMessage(client);
				break;
			}

			case PacketID::LootDropMessage: {
				OnLootDropMessage(client);
				break;
			}

			case PacketID::DebugPing: {
				OnDebugPing(client);
				break;
			}

			default: {
				std::cout << "Unknown packet id: 0x" << std::hex << static_cast<int32_t>(packetType) << std::dec << std::endl;
				break;
			}
		}
	}

	ClientPtr Server::AddClient(Packet* packet) {
		// TODO: check for duplicated, cant bother atm
		if (packet) {
			auto it = mClients.try_emplace(packet->systemAddress);
			if (it.second) {
				auto client = std::make_shared<Client>(*this, it.first->first);
				client->mId = static_cast<uint8_t>(mClients.size() - 1);

				it.first->second = std::move(client);
			}
			return it.first->second;
		}
		return nullptr;
	}

	void Server::RemoveClient(Packet* packet) {
		if (packet) {
			RemoveClientAt(packet->systemAddress);
		}
	}

	void Server::RemoveClientAt(const SystemAddress& address) {
		const auto it = mClients.find(address);
		if (it != mClients.end() && it->second) {
			const auto& client = it->second;
			mNetReport.Forget(client->GetId());
			// A vote left open by a client that dropped: its countdown goes with it, so a later connection
			// given the same id does not inherit it.
			mVoteTimers.erase(client->GetId());
			mCashOutSent.erase(client->GetId());
		}
		if (mClients.erase(address) > 0) {
			// For scripts/npc_sync.py, which ends a report here: the instance runs on with no one to send to.
			mGame.GetLua().Trace(std::format("PLAYER left=1 clients={}", mClients.size()));
		}
	}

	void Server::DisconnectOfflineForCheck() {
		RemoveClientAt(SystemAddress());
	}

	void Server::RequestClose(uint64_t nowMs) {
		// Only the Blaze/HTTP thread asks. The time first: the game thread reads the flag, then the time.
		if (!mCloseRequested.load()) {
			mCloseRequestedAt = nowMs;
			mCloseRequested = true;
		}
	}

	bool Server::HandOverCouldStillCome() const {
		if (!VoteTimerActive(Game::VoteKind::BetweenLevels) || !mGame.ChainVoteTimeoutOn()) {
			return false;
		}
		for (const auto& [id, timer] : mVoteTimers) {
			if (!timer.IsRunning() || timer.GetKind() != Game::VoteKind::BetweenLevels) {
				continue;
			}
			const auto client = GetClient(id);
			if (!client || !VoteStillOpen(client, Game::VoteKind::BetweenLevels)) {
				continue;
			}
			const auto& player = client->GetPlayer();
			if (player && !mGame.GetRewardLedger().HandedOver(player->GetId())) {
				return true;
			}
		}
		return false;
	}

	size_t Server::HandOverBeforeClose() {
		// Only a game GameManager closes because its last player left (GAME_REMOVE_WHEN_EMPTY on): any other
		// stop (the server's exit with a player in a game, a check's own game) is as before.
		if (!mCloseRequested.load() || !HandOverCouldStillCome()) {
			return 0;
		}
		std::vector<ClientPtr> due;
		for (const auto& [id, timer] : mVoteTimers) {
			if (!timer.IsRunning() || timer.GetKind() != Game::VoteKind::BetweenLevels) {
				continue;
			}
			const auto client = GetClient(id);
			if (!client || !VoteStillOpen(client, Game::VoteKind::BetweenLevels)) {
				continue;
			}
			const auto& player = client->GetPlayer();
			if (player && !mGame.GetRewardLedger().HandedOver(player->GetId())) {
				due.push_back(client);
			}
		}
		for (const auto& client : due) {
			mGame.GetLua().Trace(std::format("VOTE close client={} action=cashout", client->GetId()));
			std::cout << "GameManager: game " << mGame.GetId() << " goes before its vote countdown ended; client " << static_cast<uint32_t>(client->GetId())
				<< " cashes out now, as at the countdown's end" << std::endl;
			CashOut(client);
		}
		return due.size();
	}

	bool Server::UpdateClose(uint64_t nowMs) {
		if (mCloseReported || !mCloseRequested.load()) {
			return false;
		}
		const auto requestedAt = mCloseRequestedAt.load();
		if (!Game::GameClose::Ready(true, requestedAt, nowMs, mClients.size(), HandOverCouldStillCome())) {
			return false;
		}
		mCloseReported = true;
		std::cout << "GameManager: game " << mGame.GetId() << " is done (" << (mClients.empty() ? "its client disconnected" : "the wait for its client is over")
			<< ", " << (nowMs > requestedAt ? nowMs - requestedAt : 0) << " ms after its last player left)" << std::endl;
		Game::GameManager::PostCloseReady(mGame.GetId());
		return true;
	}

	ClientPtr Server::GetClient(Packet* packet) const {
		if (packet) {
			auto it = mClients.find(packet->systemAddress);
			if (it != mClients.end()) {
				return it->second;
			}
		}
		return nullptr;
	}

	ClientPtr Server::GetClient(uint8_t id) const {
		for (const auto& [_, client] : mClients) {
			if (client->GetId() == id) {
				return client;
			}
		}
		return nullptr;
	}

	void Server::ConnectOffline(const SporeNet::UserPtr& user, PacketObserver observer) {
		auto client = std::make_shared<Client>(*this, SystemAddress());
		client->mId = 0;
		client->mUser = user;
		client->mPlayer = mGame.AddPlayer(user, client->mId);
		mClients.emplace(SystemAddress(), client);
		mPacketObserver = std::move(observer);
		mOffline = true;
	}

	void Server::Send(BitStream& stream, const ClientPtr& client, PacketReliability reliability) {
		if (mMuted) {
			++mMutedPackets;
			return;
		}
		if (mPacketObserver) {
			stream.ResetReadPointer();

			PacketID packetType;
			stream.Read(packetType);
			mPacketObserver(to_string(packetType));
			if (mPacketBytesObserver || mPacketReliabilityObserver) {
				const auto used = static_cast<size_t>(stream.GetNumberOfBytesUsed());
				const auto* data = stream.GetData();
				std::vector<uint8_t> bytes(data + std::min<size_t>(used, 1), data + used);
				if (mPacketBytesObserver) {
					mPacketBytesObserver(static_cast<uint8_t>(packetType), bytes);
				}
				if (mPacketReliabilityObserver) {
					mPacketReliabilityObserver(static_cast<uint8_t>(packetType), bytes, reliability == RELIABLE_ORDERED);
				}
			}
			return;
		}

		// Unreliable sends go as UNRELIABLE, not UNRELIABLE_WITH_ACK_RECEIPT: RakNet 3.902 writes both as
		// UNRELIABLE on the wire (ReliabilityLayer::WriteToBitStreamFromInternalPacket) and never answers
		// the receipt, and its ClearPacketsAndDatagrams kept each such message's InternalPacket for that
		// answer, one stranded per send.
		mSelf->Send(&stream, HIGH_PRIORITY, reliability, 0, client->mSystemAddress, false);
		const bool reliable = reliability != UNRELIABLE && reliability != UNRELIABLE_SEQUENCED && reliability != UNRELIABLE_WITH_ACK_RECEIPT;
		mNetReport.CountSent(client->GetId(), reliable, static_cast<size_t>(stream.GetNumberOfBytesUsed()));
#if 1 // if logging
		stream.ResetReadPointer();

		PacketID packetType;
		stream.Read(packetType);

		switch (packetType) {
			case PacketID::ObjectiveUpdated:
			case PacketID::GameState:
				break;

			default:
				std::cout << std::format("Sent packet '{}'", to_string(packetType)) << std::endl;
				break;
		}
#endif
	}

	void Server::SendBroadcast(BitStream& stream) {
		mSelf->Send(&stream, HIGH_PRIORITY, UNRELIABLE, 0, UNASSIGNED_SYSTEM_ADDRESS, true);
	}

	void Server::OnNewIncomingConnection(Packet* packet) {
		const auto& client = AddClient(packet);
		if (!client) {
			std::cout << "OnNewIncomingConnection: Unknown client tried to connect." << std::endl;
			return;
		}

		client->SetGameState(GameState::Spaceship);

		// Read but ignore
		SystemAddress systemAddress;
		mInStream.Read(systemAddress);

		std::array<SystemAddress, MAXIMUM_NUMBER_OF_INTERNAL_IDS> mySystemAddress;
		for (decltype(auto) address : mySystemAddress) {
			mInStream.Read(address);
		}

		RakNetTime pongTime;
		mInStream.Read(pongTime);

		RakNetTime time;
		mInStream.Read(time);
		//

		std::cout << "Player connected!" << std::endl;
		std::cout << pongTime << ", " << time << std::endl << std::endl;

		SendConnected(client);
	}

	void Server::OnHelloPlayerRequest(const ClientPtr& client) {
		// Set user
		uint64_t blazeId;
		Read(mInStream, blazeId);

		client->SetUser(SporeNet::Get().GetUserManager().GetUserById(blazeId));

		// Get player (null if user is null)
		const auto& player = client->GetPlayer();
		if (!player) {
			return;
		}

		std::cout << "Hello " << client->GetUser()->get_name() << "! " << std::endl;

		// Crystals
		for (uint32_t i = 0; i < 7; ++i) {
			player->SetCatalyst(
				Game::Catalyst(
					Game::CatalystType::AoEDamage,
					utils::random::get(Game::CatalystRarity::Common, Game::CatalystRarity::Epic),
					utils::random::get<uint8_t>(0, 1)
				),
				i
			);
		}

		player->SetCatalyst(
			Game::Catalyst(
				Game::CatalystType::Health,
				Game::CatalystRarity::Rare,
				false
			),
			7
		);

		// Game state data
		auto& gameStateData = client->GetGameStateData();
		gameStateData.state = static_cast<uint32_t>(GameState::Spaceship);
		gameStateData.type = Blaze::GameType::Chain;

		// TODO: wait for party
		SendHelloPlayer(client);
		SendPartyMergeComplete(client);
		// SendDebugPing(client);
	}

	void Server::OnPlayerStatusUpdate(const ClientPtr& client) {
		const auto& player = client->GetPlayer();
		if (!player) {
			return;
		}

		uint32_t status, oldStatus;
		Read<uint32_t>(mInStream, status);

		float progress, oldProgress;
		Read<float>(mInStream, progress);

		player->GetStatus(oldStatus, oldProgress);
		player->SetStatus(status, progress);

		std::cout << "OnPlayerStatusUpdate: old(" << oldStatus << ", " << oldProgress << "); new(" << status << ", " << progress << ")" << std::endl;
		switch (status) {
			case 0x02: {
				break;
			}

			case 0x04: {
				break;
			}

			case 0x08: {
				auto& gameStateData = client->GetGameStateData();
				gameStateData.state = static_cast<uint32_t>(GameState::Dungeon);
				gameStateData.type = Blaze::GameType::Chain;

				SendGameStart(client);
				// The level's clock starts with the first GameStart (FinishLevelQuickly, the HUD clock).
				mGame.StartLevelClock();
				SendDebugPing(client);
				break;
			}

			case 0x20: {
				mGame.BeamOut(player);
				break;
			}
		}

		SendLabsPlayerUpdate(client, player);
		player->ResetUpdateBits();
	}

	void Server::OnActionCommandMsgs(const ClientPtr& client) {
		const auto& player = client->GetPlayer();
		if (!player) {
			return;
		}

		ActionCommandData command {};
		Read<ActionCommandCommonData>(mInStream, command.data);

		const auto& object = mGame.GetObjectManager().Get(command.data.objectId);
		if (!object) {
			// Could not find the object.
			return;
		}

		// What follows the common part, by type (the client builds them in 0x4def10 and 0x4d53c0).
		switch (command.data.type) {
			case ActionCommand::Movement:
			case ActionCommand::StopMovement:
			case ActionCommand::Cancel:
				Read<ActionCommandMovementData>(mInStream, command.movement);
				break;

			case ActionCommand::SwitchCharacter:
			case ActionCommand::UseInteractableObject:
				Read<uint32_t>(mInStream, command.value);
				break;

			case ActionCommand::UseCharacterAbility:
			case ActionCommand::UseSquadAbility:
				Read<ActionCommandAbilityData>(mInStream, command.ability);
				break;

			case ActionCommand::CatalystPickup:
				Read<ActionCommandCatalystData>(mInStream, command.catalyst);
				break;

			default:
				break;
		}

		HandleActionCommand(client, object, command, 0);
	}

	// The commands that carry a move part (ActionCommandMovementData).
	static bool IsMoveType(ActionCommand type) {
		return type == ActionCommand::Movement || type == ActionCommand::StopMovement || type == ActionCommand::Cancel;
	}

	void Server::OnHeroRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t abilityId,
		bool stale, bool released) {
		const auto& player = client->GetPlayer();
		uint32_t targetId = 0;
		// The rank the client checks the range at (0x9de710 range[rank]). The command's rank field is not it:
		// it is 0 in 1066 of the 1074 type 7 and 8 commands of play tests 5 and 6, and 0x4e54d0 refuses rank 0
		// (-0x270a). So a hero ability is checked at the rank the server gave the client in the character data
		// (Player::GetAbilityRank, all 1 today: player.cpp), and a squad ability, or a rank of 0 there, at rank
		// 1. INFERRED: that the client checks at the character data's rank.
		int32_t rank = 1;
		bool interaction = false;
		glm::vec3 point = command.data.position;
		switch (command.data.type) {
			case ActionCommand::UseCharacterAbility:
				if (abilityId == 0 && player) {
					abilityId = player->GetAbilityId(static_cast<uint8_t>(player->GetCurrentDeckIndex()), command.ability.index);
				}
				targetId = command.ability.targetId;
				point = command.ability.targetPosition;
				if (player) {
					rank = std::max<int32_t>(1, static_cast<int32_t>(player->GetAbilityRank(static_cast<uint8_t>(player->GetCurrentDeckIndex()),
						command.ability.index)));
				}
				break;

			case ActionCommand::UseSquadAbility:
				if (abilityId == 0 && player) {
					abilityId = player->GetAbilityId(0xFF, command.ability.index);
				}
				targetId = command.ability.targetId;
				point = command.ability.targetPosition;
				break;

			// Types 9 and 11: the client predicts them at rank 1, at the target object's position
			// (0x4e5b90 cases 9 and 11).
			case ActionCommand::CatalystPickup:
				// The client predicts PickUpCrystal (0x4e5b90 case 9).
				abilityId = utils::hash_id("PickUpCrystal");
				targetId = command.catalyst.objectId;
				interaction = true;
				break;

			case ActionCommand::UseInteractableObject:
				// The object's own interactable ability (0x9d8a40).
				targetId = command.value;
				interaction = true;
				abilityId = 0;
				if (const auto target = mGame.GetObjectManager().Get(command.value); target && target->GetInteractableData()) {
					abilityId = target->GetInteractableData()->GetAbility();
				}
				break;

			default:
				return;
		}
		if (interaction) {
			if (const auto target = mGame.GetObjectManager().Get(targetId)) {
				point = target->GetPosition();
			}
		}
		const auto sync = command.data.unk[0];
		if (released) {
			mGame.GetHeroWalker().OnReleased(object, abilityId, rank, targetId, point, sync);
			return;
		}
		// The server holds a request that comes while it counts the hero busy (AnswerAbilityRequest,
		// AnswerSquadRequest), and the client predicts it only then: so does the walk (OnReleased).
		const bool busy = Game::HeroAction::IsBusy(client->GetBusyWindow(), object->GetId(), utils::get_milliseconds());
		mGame.GetHeroWalker().OnRequest(object, abilityId, rank, targetId, point, interaction, stale, command.data.position, busy, sync);
	}

	void Server::TraceAction(const std::string& line) {
		mGame.GetLua().Trace("ACTION " + line);
	}

	void Server::HandleActionCommand(const ClientPtr& client, const Game::ObjectPtr& object, ActionCommandData command, uint32_t abilityId) {
		const auto& player = client->GetPlayer();
		if (!player || !object) {
			return;
		}

		// Every command, so that a play test shows what each type is sent for (type 10 especially).
		// sync is the request's sync byte (byte 1, 0x4d53c0); the two bytes after it are traced as they come.
		{
			const auto type = static_cast<uint32_t>(command.data.type);
			std::string line = std::format("command type={} object={} sync={} bytes={},{} stamp={}", type, object->GetId(),
				command.data.unk[0], command.data.unk[1], command.data.unk[2], command.data.inputSyncStamp);
			switch (command.data.type) {
				case ActionCommand::UseCharacterAbility:
				case ActionCommand::UseSquadAbility:
					line += std::format(" index={} rank={} userData={} target={} unk={}", command.ability.index, command.ability.rank,
						static_cast<int32_t>(command.ability.userData), command.ability.targetId, command.ability.unk);
					break;

				case ActionCommand::Movement:
				case ActionCommand::StopMovement:
				case ActionCommand::Cancel: {
					const auto& goal = command.movement.goalPosition;
					line += std::format(" goal={:.1f},{:.1f},{:.1f} flags={:#x} unk={},{}", goal.x, goal.y, goal.z, command.movement.goalFlags,
						command.movement.unk, command.movement.unk2);
					break;
				}

				default:
					line += std::format(" value={}", command.value);
					break;
			}
			if (command.data.type == ActionCommand::Cancel) {
				const auto& pending = client->GetPendingBasicAttack();
				line += pending ? std::format(" held={}", pending->command.data.unk[0]) : std::string(" held=none");
			}
			TraceAction(line);
		}

		// The client moves its hero itself and stamps every command with where the hero is.
		// The server does not walk heroes, so this is the only place it learns where one
		// stopped or stands when casting, and shots start from there. Taken for the player's
		// own hero only, and simulated only, so nothing is sent back to move the client's pose.
		// Except from a command the client built before it saw a server move of the hero: a teleport
		// raises the hero's stamp (0xa09b39) and the client stamps commands with it (0x4ded90), so an
		// older stamp carries the spot the hero left and pulled it back. Approximate: only older
		// stamps are refused, in case the client also raises it itself.
		// A check's hero is no deck's: there, the player's hero is the object it controls.
		bool stale = false;
		const auto deployed = player->GetDeployedCharacterObject();
		const bool ownHero = deployed ? object == deployed : object->IsPlayerControlled() && object->GetPlayerIndex() == player->GetId();
		if (ownHero) {
			const auto lead = static_cast<int32_t>(command.data.inputSyncStamp - object->GetInputSyncStamp());
			stale = lead < 0;
			const auto drift = mGame.GetHeroPositionCheck().Judge(object, static_cast<uint32_t>(command.data.type),
				IsMoveType(command.data.type) ? command.movement.unk2 : 0, command.data.position, stale);
			// HERO_POSITION_ENFORCE (off by default): an impossible stamp is refused and the client snapped back.
			stale = stale || mGame.GetHeroPositionCheck().Enforce(object, drift);
			if (!stale) {
				mGame.GetHeroWalker().Rebase(object, command.data.position);
			} else {
				// The client learns the stamp only from field 2 of the ObjectUpdate that follows the raise
				// (ObjectTeleport's 0x5392f0 does not set hero+0x58), sent once and unreliably: lost, every
				// later command stayed stale and the hero's server position stayed where the teleport put it.
				// So a stale command has the stamp sent again with the next update.
				object->SetInputSyncStamp(object->GetInputSyncStamp());
				mGame.GetLua().Trace(std::format("STALE object={} stamp={} server={}", object->GetId(),
					command.data.inputSyncStamp, object->GetInputSyncStamp()));
			}
		}

		// A request ends or keeps the hero's walk as the client's own prediction does when it sends it
		// (0x4d5a90), before any answer, hold, refusal or duplicate drop here (HeroWalker, HERO_WALK). A copy
		// of a request the server already accepted is predicted too: 0x4d5a90 predicts only a sync newer than
		// the slot's gate byte, but the gate moves only when the type 1 reaches the client (0x4d64d0 case 1),
		// and a copy that reaches the server after it sent the type 1 was sent before the client had it, so
		// the client predicted it (unless its hero was busy). Not modelled: the gate byte itself, a sync
		// older than it that the client refuses (0x4d5a90's 0x32 window).
		if (ownHero) {
			OnHeroRequest(client, object, command, abilityId, stale);
		}

		// A request sent again. The client's pursuit arrival (0x4d5f50) builds its retry with the pursuit
		// slot's sync, target 0 and the flag byte 1 (0x4d53c0), and can send it a second time: its local
		// range check for the retry (0x4e54d0 -> 0x9de710, against the stored point only) can put the same
		// sync back into the slot (0x4d5a90, result 3) before the type 1 for it comes, and the next request
		// then refills the slot's point. It also retries a request it judged out of range itself, which
		// the server had already run. Taken as new, the copy was held behind the swing it duplicated, the
		// player's real next request answered "held dropped" for it (0x4dec70 clears it on the client), and
		// it ran later as a second targetless swing that froze the hero (sync 151, 0.9 s, play test 5).
		// So a retry is known by its sync: one the server accepted (type 1) is dropped unanswered. The type 1
		// for it clears the client's pending and pursuit slots (0x4d64d0 case 1, any sync) and moves its gate
		// byte to the sync once it arrives; a copy the client sent before that was predicted on the client and
		// is predicted here too (OnHeroRequest, above), only its answer is dropped.
		// One that arrives for a live chase casts what the chase asked for: the client rebuilds the index as
		// the first bar slot with the same id (0x4d50e0), so a squad slot comes back as a hero slot (7 -> 4)
		// and a request made before the type 8 came takes its sync (case 8 does not compare it). One for a
		// chase the server already ended (another cast in between) is answered at once: case 2 with that
		// sync ends the client's pursuit. A copy of a request the server still holds (busy or cooldown, not
		// answered yet) is dropped too: taken as new, it replaced the held one, whose type 2 ended the chase
		// and the client's prediction, and the copy then ran with no target. The sync rules used here are
		// read from the client: 0x4d64d0 cases 1, 2 and 8, 0x4d5a90 (result 3), 0x4d5f50, 0x4d53c0 and
		// 0x4d50e0. The windows they are kept for are INFERRED (RequestSyncs).
		if ((command.data.type == ActionCommand::UseCharacterAbility || command.data.type == ActionCommand::UseSquadAbility) &&
			Game::RequestSyncs::IsRetryShape(command.ability.targetId, command.ability.unk)) {
			const auto sync = command.data.unk[0];
			auto& syncs = client->GetRequestSyncs();
			// The game clock, as the chase's (CastPursuit::timeoutMs is counted with it).
			const auto now = mGame.GetTime();
			if (syncs.Was(sync, Game::RequestSyncs::Answer::Accepted, now)) {
				TraceAction(std::format("duplicate object={} sync={} index={} cause=accepted", object->GetId(), sync, command.ability.index));
				return;
			}
			for (const bool squad : { false, true }) {
				if (const auto& pending = client->GetPendingBasicAttack(squad);
					pending && pending->command.data.unk[0] == sync && pending->command.data.objectId == command.data.objectId) {
					TraceAction(std::format("duplicate object={} sync={} index={} cause=held", object->GetId(), sync, command.ability.index));
					return;
				}
			}
			if (const auto chase = mGame.FindChase(object->GetId(), sync)) {
				if (chase->abilityId != abilityId || chase->index != command.ability.index || command.data.type != ActionCommand::UseCharacterAbility) {
					TraceAction(std::format("retry object={} sync={} index={}->{} ability={}", object->GetId(), sync, command.ability.index,
						chase->index, chase->abilityId));
				}
				// Only a hero's own ability is chased (AnswerAbilityRequest; a squad request never pursues).
				command.data.type = ActionCommand::UseCharacterAbility;
				command.ability.index = static_cast<uint8_t>(chase->index);
				command.ability.rank = chase->rank;
				abilityId = chase->abilityId;
			} else if (syncs.Was(sync, Game::RequestSyncs::Answer::Pursued, now)) {
				RejectRequest(client, sync, command.data.objectId, "chase ended");
				return;
			}
		}

		// A request is for the hero that is out. One for another hero (built before the client handled a
		// swap's PlayerCharacterDeploy) or for one out of the world (swapped out, beamed out: UndeployHero)
		// is refused: answered, it ran the deployed hero's ability on the hidden one, from where it was left.
		switch (command.data.type) {
			case ActionCommand::UseCharacterAbility:
			case ActionCommand::UseSquadAbility:
			case ActionCommand::CatalystPickup:
			case ActionCommand::UseInteractableObject:
				if ((deployed && deployed != object) || object->IsInSquadReserve()) {
					RejectRequest(client, command.data.unk[0], command.data.objectId, "hero not out");
					return;
				}
				break;

			default:
				break;
		}

		switch (command.data.type) {
			// Movement
			case ActionCommand::Movement: {
				const auto& locomotionData = object->GetLocomotionData();
				if (!locomotionData) {
					return;
				}

				if (teleportMovement) {
					command.movement.goalFlags = 0x020;
				}

				locomotionData->SetGoalPosition(command.movement.goalPosition);
				// A stale command's walk starts where the server has the hero, not where it was.
				locomotionData->SetPartialGoalPosition(stale ? object->GetPosition() : command.data.position);
				locomotionData->SetGoalFlags(locomotionData->GetGoalFlags() | command.movement.goalFlags);
				if (teleportMovement) {
					// A hero's stop is no teleport any more (Instance::MoveObject): this one is.
					locomotionData->TeleportAndFace(command.movement.goalPosition, glm::vec3(0.f));
				}

				mGame.MoveObject(object, *locomotionData, Game::Instance::MoveOrigin::Player);
				if (ownHero) {
					if (locomotionData->GetGoalFlags() & 0x020) {
						// A stop (0x020): MoveObject put the hero on the goal and ended its walk, but not the
						// HeroWalkState Rebase kept going, which re-planned the old goal within 250 ms.
						mGame.GetHeroWalker().End(object, "stopflag", object->GetPosition());
					} else {
						mGame.GetHeroWalker().Walk(object, command.movement.goalPosition, stale, command.data.position);
					}
				}

				// A move ends a held attack, and a basic request still waiting is answered.
				RejectPendingBasicAttack(client);
				RejectPendingInteraction(client, "move");
				// And the client's pursuit (0x4e5b90 case 3 clears its slot +0x84/+0x88). The chase is kept
				// for a request the client still had queued and pursues after the move (CastPursuit::EndByMove;
				// how long it is kept is INFERRED).
				mGame.EndChaseByMove(object->GetId());

				// A move order is a new action (the client's move-goal setter 0xa148c0 raises it).
				if (auto events = mGame.GetActionEvents()) {
					events->StartedNewAction(object->GetId());
				}
				break;
			}

			// Stop moving
			case ActionCommand::StopMovement: {
				const auto& locomotionData = object->GetLocomotionData();
				if (!locomotionData) {
					// Object cannot move anyways.
					return;
				}

				// The client's pursuit ends with its stop (0x4e5b90 case 4 clears its slot +0x84/+0x88); the
				// chase is kept as for a move (CastPursuit::EndByMove). INFERRED for a stop: a queued request
				// surviving it is assumed by analogy with the move (both end at 0x4d50d0); only a retry after
				// a move has been logged.
				mGame.EndChaseByMove(object->GetId());

				// The player's own stop, while the hero walks where its client walks it. The client stopped the
				// hero itself as it sent this (0x4df800 -> 0x4df6e0 -> 0x4e5b90 case 4 -> 0xa14d70), so the
				// stop is not sent back to it: it takes a LocomotionDataUpdate for its own hero too (0x539900,
				// no local-avatar check), and one that came after its next move order stopped that walk until
				// the move after it. Other players' clients still get it. A walk the server gives the hero (a
				// charge) is stopped on its client as before: that client learns of it only this way. So is a
				// jump the server gives it: cut short, Stop() makes it a teleport down to the ground, which
				// every client needs (the clients play a jump on to its end).
				const bool playersStop = ownHero && !locomotionData->IsServerWalk() && !locomotionData->IsJumping();
				if (playersStop && !stale) {
					// Where the command says it stopped, not the server's guess along the walk (Stop() would
					// take that from a walk under way).
					locomotionData->EndWalk();
				}
				locomotionData->Stop();
				if (playersStop) {
					locomotionData->Unmark();
					locomotionData->ClearTeleport();
					for (const auto& [_, other] : mClients) {
						if (other != client) {
							SendLocomotionMove(other, object, *locomotionData);
						}
					}
				}
				break;
			}

			// Switch hero
			case ActionCommand::SwitchCharacter: {
				// The client stops the commanding hero (0x4e5b90 case 5).
				if (ownHero) {
					mGame.GetHeroWalker().End(object, "swap", stale ? std::nullopt : std::optional<glm::vec3>(command.data.position));
				}
				RejectPendingBasicAttack(client);
				RejectPendingBasicAttack(client, true);
				RejectPendingInteraction(client, "swap");
				// Refused where the client itself would refuse it (0x9c2b30).
				mGame.RequestSwap(player, command.value);
				break;
			}

			// Ability
			case ActionCommand::UseCharacterAbility: {
				// The client's pursuit sending a request the server already accepted (HeroAction::IsResendOfAccepted):
				// no reply. Seen in play: EnergySentinelActive's sync sent again with index 4, refused "no ability".
				if (Game::HeroAction::IsResendOfAccepted(client->GetBusyWindow(), object->GetId(), command.data.unk[0], utils::get_milliseconds())) {
					TraceAction(std::format("ignored object={} sync={} index={} cause=resend of accepted", object->GetId(), command.data.unk[0],
						command.ability.index));
					break;
				}
				if (abilityId != 0) {
					AnswerAbilityRequest(client, object, command, abilityId, 0);
				} else {
					UseCharacterAbility(client, object, command);
				}
				break;
			}

			// Squad ability
			case ActionCommand::UseSquadAbility: {
				AnswerSquadRequest(client, object, command, abilityId != 0 ? abilityId : player->GetAbilityId(0xFF, command.ability.index), 0);
				break;
			}

			// Catalyst pickup
			case ActionCommand::CatalystPickup: {
				// The client predicts PickUpCrystal for it (0x4e5b90 case 9).
				AnswerInteraction(client, object, command, command.catalyst.objectId, utils::hash_id("PickUpCrystal"));
				break;
			}

			// Type 10. The client sends it from 0x4dfb20, which its input code calls when a held or
			// repeating basic attack ends: the button let go (0x44d2e0), a press that starts something
			// else (0x44d3a0), the switch to a move (0x44d740, 0x44d470). It installs no new request (no
			// new sync byte, 0x4dfbe0 is not called) and its own handling of it changes nothing
			// (0x4e5b90 has no case 10), so the swing under way plays on there. Here too: only the basic
			// still waiting is answered, and the chase for a cast forgotten. It used to end the running
			// cast (CancelAction), which dropped hits the client was still showing and let the next
			// swing in early.
			case ActionCommand::Cancel: {
				// The client may have predicted the held request already: it does once its hero is free and
				// the ability ready, and its clock runs behind the server's. Dropped then, the type 2 would
				// cut that swing (0x4d64d0 case 2 resets its animation), so one the server can answer now is
				// answered. One that still waits here the client cannot have predicted yet, and the type 10
				// took its place in the client's queue (0x4dfb20), so it never will: that one is dropped.
				AnswerPendingIfReady(client, false);
				RejectPendingBasicAttack(client);
				// The chase stays: 0x4dfb20 only sets the queued request's bytes, and nothing on the type-10
				// path touches the client's pursuit slot (0x4e5b90 has no case 10), so its arrival retry still
				// comes. Forgotten here, that retry ran with no target (sync 228, play test 5).
				break;
			}

			// Interactable
			case ActionCommand::UseInteractableObject: {
				// The client predicts the object's interactable ability (0x9d8a40: +0x2f0's ability, a door's
				// or switch's own).
				const auto target = mGame.GetObjectManager().Get(command.value);
				const auto* interactable = target ? target->GetInteractableData().get() : nullptr;
				const uint32_t predictedId = interactable ? interactable->GetAbility() : 0;
				RejectPendingInteraction(client, "another touch");
				if (!HoldInteraction(client, object, command, command.value, predictedId)) {
					AnswerInteraction(client, object, command, command.value, predictedId);
				}
				break;
			}

			// The HUD's overdrive button (0x4e84f0 sends the command with one byte and no request).
			case ActionCommand::Overdrive: {
				if (ownHero) {
					mGame.RequestOverdrive(player, object);
				}
				break;
			}

			// Dancing (/dance command)
			case ActionCommand::Dance: {
				// TODO: proper function for dancing
				mGame.SendAnimationState(object, utils::hash_id("emote_dance_all"), false);
				break;
			}

			// Taunting (/taunt command)
			case ActionCommand::Taunt: {
				// TODO: proper function for taunting
				mGame.SendAnimationState(object, utils::hash_id("emote_taunt_all"), false);
				break;
			}

			default:
				break;
		}
	}

	// A held basic attack waits this long at most for the swing before it (Darkspin's
	// ability_basic.go gives a pending repeat its delay plus 2 s; a basic swing is under 1 s).
	constexpr uint64_t PendingBasicAttackLifetimeMs = 3000;

	void Server::UseCharacterAbility(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint64_t expiresAt) {
		const auto& player = client->GetPlayer();
		const uint8_t creatureIndex = static_cast<uint8_t>(player->GetCurrentDeckIndex());
		AnswerAbilityRequest(client, object, command, player->GetAbilityId(creatureIndex, command.ability.index), expiresAt);
	}

	void Server::AnswerAbilityRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t abilityId, uint64_t expiresAt) {
		const auto& player = client->GetPlayer();

		// Scripts place shots with this, so it has to be where the hero faces now.
		object->SetOrientation(command.data.orientation);

		CombatData combatData {};
		combatData.targetId = command.ability.targetId;
		combatData.cursorPosition = command.ability.cursorPosition;
		combatData.targetPosition = command.ability.targetPosition;
		const uint8_t creatureIndex = static_cast<uint8_t>(player->GetCurrentDeckIndex());
		combatData.abilityId = abilityId;
		combatData.abilityRank = command.ability.rank;
		combatData.unk[0] = command.ability.rank;
		combatData.unk[1] = command.ability.unk;
		combatData.valueFromActionResponse = command.ability.userData;

		// The client dereferences its ability lookup without a null check, so an
		// unknown id in the response crashes it. Ids from the player class are valid.
		std::cout << "UseCharacterAbility id: 0x" << std::hex << combatData.abilityId << std::dec
			<< " index: " << command.ability.index
			<< " hero: " << static_cast<uint32_t>(creatureIndex)
			<< " target: " << command.ability.targetId
			<< " seq: " << static_cast<uint32_t>(command.data.unk[0]) << std::endl;
		if (combatData.abilityId == 0) {
			RejectRequest(client, command.data.unk[0], command.data.objectId, "no ability");
			return;
		}
		// The client never asks for a locked index (0x4df1f0 refuses it first, -0x2704), so this only
		// covers a request sent before the count reached it. The native reply for it is not known.
		if (!player->IsAbilityUnlocked(command.ability.index)) {
			RejectRequest(client, command.data.unk[0], command.data.objectId, "locked");
			return;
		}

		// The client sends a held basic up to 250 ms before the action before it lets go of the hero, an
		// active up to 1 s before (0x4df1f0 against 0x4de940's busy time), and predicts either only once
		// that is over. Answered sooner, the server would start a cast the client has not predicted: the
		// reply makes it the client's action at once (0x4dee10, case 1) and its animation cuts the swing
		// still on screen, while that swing's hit still lands here.
		const bool basicSlot = command.ability.index == 0;
		const auto now = utils::get_milliseconds();
		if (const auto& window = client->GetBusyWindow(); Game::HeroAction::IsBusy(window, object->GetId(), now)) {
			HoldBasicAttack(client, command, abilityId, expiresAt, std::format("busy sync={} until=+{}", window->sync, window->end - now));
			return;
		}

		if (mGame.PursueBeforeCast(object, combatData, command.data.unk[0], command.ability.index)) {
			RejectPendingBasicAttack(client);
			TraceAction(std::format("reply=8 object={} sync={} ability={} target={}", object->GetId(), command.data.unk[0],
				combatData.abilityId, combatData.targetId));
			client->GetRequestSyncs().Record(command.data.unk[0], Game::RequestSyncs::Answer::Pursued, mGame.GetTime());
			SendActionPursuit(client, command.data.unk[0], object->GetId());
			mGame.GetHeroWalker().OnPursuit(object, combatData.abilityId, combatData.abilityRank, combatData.targetId, command.data.unk[0]);

			// The hero walks to its target first, which is a new action too (0xa149c0).
			if (auto events = mGame.GetActionEvents()) {
				events->StartedNewAction(object->GetId());
			}
			return;
		}

		// The reply carries the cooldown, so the cast is paid for before it goes.
		const auto answer = mGame.PayForCast(object, combatData.abilityId, combatData.abilityRank, 500);
		if (!answer.allowed) {
			// The client predicts each request and holds it until it is answered. A held basic attack
			// asks again before its swing ends; answered "accepted, ends now", the client pulled the
			// arm back and swung twice. It waits for the swing instead and replaces any older one, as
			// Darkspin's pending basic does. Any other refusal is rejected and leaves a waiting one.
			if (answer.waits && basicSlot) {
				// A pursuit's retry came without its target, and Decide has ended the chase that named it:
				// the held copy keeps the target, or its release would cast at nothing.
				ActionCommandData held = command;
				held.ability.targetId = combatData.targetId;
				HoldBasicAttack(client, held, abilityId, expiresAt, "cooldown");
			} else {
				RejectRequest(client, command.data.unk[0], command.data.objectId, "refused");
			}
			return;
		}

		// An accepted action replaces a waiting basic attack.
		RejectPendingBasicAttack(client);

		const auto request = AcceptRequest(client, object, command, combatData.abilityId, combatData.abilityRank,
			answer.cooldownMs, answer.manual);

		const auto weaponDamage = player->GetWeaponDamage(creatureIndex);
		if (const auto& attributes = object->GetAttributeData(); attributes && player->GetCreatureClass(creatureIndex)) {
			attributes->SetWeaponDamage(std::get<0>(weaponDamage), std::get<1>(weaponDamage));
		}

		const bool scripted = mGame.UseAbility(object, combatData, request);
		if (!scripted) {
			mGame.GetLua().Trace("NOT-RUN ability=" + std::to_string(combatData.abilityId) + " index=" + std::to_string(command.ability.index));
		}
		if (!scripted && command.ability.index == 0 && !mGame.GetLua().GetAbility(combatData.abilityId)) {
			mGame.WeaponAttack(object, command.ability.targetId, combatData.abilityId, weaponDamage);
		}
	}

	void Server::AnswerSquadRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t abilityId, uint64_t expiresAt) {
		//
		object->SetOrientation(command.data.orientation);

		//
		CombatData combatData {};
		combatData.targetId = command.ability.targetId;
		combatData.cursorPosition = command.ability.cursorPosition;
		combatData.targetPosition = command.ability.targetPosition;

		combatData.abilityId = abilityId;
		combatData.abilityRank = 0;

		combatData.unk[0] = command.ability.rank;
		combatData.unk[1] = command.ability.unk;
		combatData.valueFromActionResponse = command.ability.userData;

		// See UseCharacterAbility: an unknown id in the response crashes the client.
		std::cout << "Squad ability index: " << static_cast<uint32_t>(command.ability.index)
			<< " ID: 0x" << std::hex << combatData.abilityId << std::dec
			<< " target: " << combatData.targetId << std::endl;

		if (combatData.abilityId == 0) {
			TraceAction(std::format("unanswered object={} sync={} cause=no squad ability", object->GetId(), command.data.unk[0]));
			return;
		}
		// As for a hero's own ability: a squad slot opens only at a count of 5 or more (0x9c2a60).
		if (const auto& player = client->GetPlayer(); player && !player->IsAbilityUnlocked(command.ability.index)) {
			RejectRequest(client, command.data.unk[0], command.data.objectId, "locked");
			return;
		}

		// The client sends a squad ability at once, busy or not, and plays it only once its hero is free
		// (0x4df800: 0x4df5b0 sends, 0x4df650 applies when 0x4df380 says 1), so it waits as an active does.
		const auto now = utils::get_milliseconds();
		if (const auto& window = client->GetBusyWindow(); Game::HeroAction::IsBusy(window, object->GetId(), now)) {
			HoldBasicAttack(client, command, abilityId, expiresAt, std::format("busy sync={} until=+{}", window->sync, window->end - now), true);
			return;
		}

		const auto answer = mGame.PayForCast(object, combatData.abilityId, combatData.abilityRank, 2000);
		if (!answer.allowed) {
			RejectRequest(client, command.data.unk[0], command.data.objectId, "refused");
			return;
		}
		RejectPendingBasicAttack(client);
		const auto request = AcceptRequest(client, object, command, combatData.abilityId, combatData.abilityRank,
			answer.cooldownMs, answer.manual);
		mGame.UseAbility(object, combatData, request);
	}

	Game::HeroAction::CastRequest Server::AcceptRequest(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command,
		uint32_t abilityId, int32_t rank, uint32_t cooldownMs, bool manual) {
		namespace HeroAction = Game::HeroAction;

		// The step the client predicted with (the userData it sent, 0x4d5a90) and the one to tell it next,
		// as native 0x9de510 picks them; the step's release is the end of the busy window (0x9e0ae0).
		const auto& ability = mGame.GetLua().GetAbility(abilityId);
		const bool basic = ability && ability->IsBasic();
		HeroAction::Step step;
		HeroAction::StepTiming timing;
		if (ability) {
			step = HeroAction::ChooseStep(ability->GetSequence(), basic, command.ability.userData, utils::random::get<uint32_t>(0u, 0xFFFFu));
			timing = ability->GetStepTiming(step.play.value_or(0), rank, object->GetId());
		}

		// The real clock: the cast's waits count from it (WaitUntilTime, from the thread's start), and the
		// update's clock can be 50 ms behind.
		const auto now = utils::get_milliseconds();
		const float attackSpeed = object->GetAttributeValue(Game::AttributeType::AttackSpeedScale);

		HeroAction::Accepted reply;
		reply.sync = command.data.unk[0];
		reply.abilityId = abilityId;
		reply.abilityIndex = command.ability.index;
		reply.times = HeroAction::MakeReplyTimes(now, timing, basic, attackSpeed, manual, cooldownMs);
		// No global cooldown: the client's +0x248 stays false (as before).
		reply.globalCooldownEnd = now;
		reply.step = step.play.value_or(HeroAction::keepStep);
		reply.userData = step.next;
		SendActionAccepted(client, reply);
		// Case 1 clears the client's in-range slot (+4) whatever the sync, so a later reply 8 re-aims nothing.
		mGame.GetHeroWalker().OnAnswer(object->GetId(), reply.sync, true);
		// A copy of this request is dropped (HandleActionCommand), and the client's pursuit ends with any
		// type 1 (0x4d64d0 case 1 clears +0x34 whatever the sync), so the server's chase does too.
		client->GetRequestSyncs().Record(reply.sync, Game::RequestSyncs::Answer::Accepted, mGame.GetTime());
		mGame.ForgetChase(object->GetId());

		// When the client counts its hero free again: the commit, or a channel's minimum time (0x4dec20).
		const auto freeAt = HeroAction::FreeAt(reply.times, ability ? ability->GetMinimumChannelMs() : std::nullopt);
		TraceAction(std::format("reply=1 object={} sync={} ability={} index={} step={} userData={} start={} commit=+{} free=+{} cooldown=+{} gcd=+0 basic={} manual={} hit={:.3f} release={:.3f} speed={:.2f}",
			object->GetId(), reply.sync, abilityId, reply.abilityIndex, static_cast<int32_t>(reply.step), static_cast<int32_t>(reply.userData),
			now, reply.times.commit - now, freeAt - now, reply.times.cooldownEnd - now, basic, manual, timing.hit, timing.release, attackSpeed));

		if (freeAt > now) {
			client->SetBusyWindow(HeroAction::BusyWindow { object->GetId(), reply.sync, freeAt, reply.times.commit });
		} else {
			client->SetBusyWindow(std::nullopt);
		}

		return HeroAction::CastRequest { step.play, reply.sync };
	}

	void Server::HoldBasicAttack(const ClientPtr& client, const ActionCommandData& command, uint32_t abilityId, uint64_t expiresAt, const std::string& cause,
		bool squad) {
		// The client's newer request took the older one's place in its queue (0x4dfbe0), so the older one
		// is answered: it was never predicted.
		RejectPendingBasicAttack(client, squad);
		const auto expires = expiresAt ? expiresAt : mGame.GetTime() + PendingBasicAttackLifetimeMs;
		client->SetPendingBasicAttack(PendingBasicAttack { command, expires, abilityId }, squad);
		TraceAction(std::format("held object={} sync={} ability={} index={} userData={} cause={}", command.data.objectId, command.data.unk[0], abilityId,
			command.ability.index, static_cast<int32_t>(command.ability.userData), cause));
	}

	void Server::RejectRequest(const ClientPtr& client, uint8_t sequence, uint32_t objectId, const std::string& cause) {
		TraceAction(std::format("reply=2 object={} sync={} userData=-1 cause={}", objectId, sequence, cause));
		SendActionReject(client, sequence, objectId);
		// Case 2 clears the client's in-range slot (+4) when the sync is its own.
		mGame.GetHeroWalker().OnAnswer(objectId, sequence, false);
		// A type 2 with the chase's sync ends the client's pursuit (0x4d64d0 case 2).
		mGame.ForgetChase(objectId, sequence);
	}

	void Server::RejectPendingBasicAttack(const ClientPtr& client, bool squad) {
		const auto& pending = client->GetPendingBasicAttack(squad);
		if (!pending) {
			return;
		}
		// The client still holds that request's prediction, so it is answered, not dropped.
		const auto sequence = pending->command.data.unk[0];
		const auto objectId = pending->command.data.objectId;
		client->SetPendingBasicAttack(std::nullopt, squad);
		RejectRequest(client, sequence, objectId, "held dropped");
	}

	void Server::ReleaseHeroRequest(const ClientPtr& client, uint32_t objectId, uint8_t sync, const std::string& cause) {
		const auto& window = client->GetBusyWindow();
		const auto now = utils::get_milliseconds();
		const bool current = window && window->objectId == objectId && window->sync == sync;
		TraceAction(std::format("reply=4 object={} sync={} cause={} early={}", objectId, sync, cause,
			current && now < window->commit ? std::format("{}ms", window->commit - now) : std::string("no")));
		SendActionRelease(client, sync);
		if (current) {
			client->SetBusyWindow(std::nullopt);
		}
	}

	void Server::AnswerInteraction(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t targetId,
		uint32_t predictedId) {
		// Types 9 and 11 are predicted as a request is (0x4e5b90 cases 9 and 0xb -> 0x4d5a90), and the client
		// counts its hero busy until the answer (0x4de940 while 0x4d5250 has the request), 3 s at most,
		// deferring every move and request. A clean request: the command's union holds the target there,
		// not an ability's index and step.
		const auto& player = client->GetPlayer();
		ActionCommandData request {};
		request.data = command.data;

		// The interactable's own ability (an obelisk's) is accepted and cast for it; its type 4 comes from
		// the cast (nAbility.ReleaseAgent, or its end), as for any request. Its animation goes ungated, as
		// native nGameObject.SetAnimationState sends it (0xa01670), so the client plays it once more.
		if (const auto abilityId = mGame.GetInteractionAbility(object, targetId)) {
			const auto cast = AcceptRequest(client, object, request, abilityId, 1, 0, false);
			mGame.InteractWithObject(player, object, targetId, cast);
			return;
		}

		// The server's own pickup is done at once: accepted with what the client predicted and let go at
		// once, as Darkspin answers a pickup (Accept, then ReleaseResponse), so the client's pickup animation
		// plays on (a type 2 resets it, 0x4d64d0 case 2). The reply's ability must be one the client knows
		// (0x9dac00 is not null-checked), so with none the request is refused.
		mGame.InteractWithObject(player, object, targetId);
		if (predictedId != 0 && mGame.GetLua().GetAbility(predictedId)) {
			const auto cast = AcceptRequest(client, object, request, predictedId, 1, 0, false);
			ReleaseHeroRequest(client, object->GetId(), cast.sync, "pickup");
		} else {
			RejectRequest(client, command.data.unk[0], command.data.objectId, "nothing to use");
		}
	}

	bool Server::AnswerPendingIfReady(const ClientPtr& client, bool squad) {
		const auto& pending = client->GetPendingBasicAttack(squad);
		if (!pending) {
			return true;
		}

		// The hero it was for, which must still be the one out (a check's hero is no deck's) and in the
		// world: RETURN TO SHIP and the exit undeploy it without a swap (UndeployHero).
		const auto& player = client->GetPlayer();
		const auto deployed = player ? player->GetDeployedCharacterObject() : nullptr;
		const auto object = mGame.GetObjectManager().Get(pending->command.data.objectId);
		if (!player || !object || (deployed && deployed != object) || object->IsInSquadReserve() || object->GetHealth() <= 0 ||
			mGame.GetTime() >= pending->expiresAt) {
			RejectPendingBasicAttack(client, squad);
			return true;
		}

		// A squad ability is paid for at rank 0, as AnswerSquadRequest pays for it.
		if (Game::HeroAction::IsBusy(client->GetBusyWindow(), object->GetId(), utils::get_milliseconds()) ||
			!mGame.IsCastReady(object, pending->abilityId, squad ? 0 : pending->command.ability.rank)) {
			return false;
		}

		// A retry that is refused again keeps the first request's expiry.
		const auto [command, expiresAt, abilityId] = *pending;
		client->SetPendingBasicAttack(std::nullopt, squad);
		// The client predicts a request it held once its hero is free, or (a cooldown) plays the cast this
		// answer starts: its walk goes on, ends or pursues now (INFERRED timing, HeroWalker::OnReleased).
		if (deployed ? object == deployed : object->IsPlayerControlled()) {
			OnHeroRequest(client, object, command, abilityId, false, true);
		}
		if (squad) {
			AnswerSquadRequest(client, object, command, abilityId, expiresAt);
		} else {
			AnswerAbilityRequest(client, object, command, abilityId, expiresAt);
		}
		return true;
	}

	void Server::ReportNet() {
		if (!mSelf || mClients.empty()) {
			return;
		}

		const uint64_t now = utils::get_milliseconds();
		for (const auto& [address, client] : mClients) {
			if (!client || !mNetReport.Due(client->GetId(), now)) {
				continue;
			}

			// GetStatistics and GetAveragePing take no lock: they read counters RakNet's thread writes,
			// which is fine for a line once a minute.
			std::optional<LinkSample> sample;
			RakNetStatistics stats {};
			if (mSelf->GetStatistics(address, &stats)) {
				LinkSample& link = sample.emplace();
				link.pingMs = mSelf->GetAveragePing(address);
				link.bytesPushed = stats.runningTotal[USER_MESSAGE_BYTES_PUSHED];
				link.bytesSent = stats.runningTotal[USER_MESSAGE_BYTES_SENT];
				link.bytesResent = stats.runningTotal[USER_MESSAGE_BYTES_RESENT];
				link.actualBytesSent = stats.runningTotal[ACTUAL_BYTES_SENT];
				link.actualBytesReceived = stats.runningTotal[ACTUAL_BYTES_RECEIVED];
				link.resendBufferMessages = stats.messagesInResendBuffer;
				link.resendBufferBytes = stats.bytesInResendBuffer;
				for (const auto messages : stats.messageInSendBuffer) {
					link.sendBufferMessages += messages;
				}
			}
			std::cout << mNetReport.Report(client->GetId(), now, sample) << std::endl;
		}
	}

	void Server::UpdatePendingBasicAttacks() {
		for (const auto& [_, client] : mClients) {
			// The hero's own request first: the client plays its queued request before its squad ability,
			// which then waits for that action to end (0x4df800 runs 0x4df1f0 before 0x4df380).
			if (AnswerPendingIfReady(client, false) && !client->GetPendingBasicAttack()) {
				AnswerPendingIfReady(client, true);
			}
			UpdatePendingInteraction(client);
		}
	}

	namespace {
		// Metres past the obelisk ability's range a touch still runs at once (CastPursuit::slack). The client
		// stops its own walk at 0.9 of the range.
		constexpr float interactSlack = Game::CastPursuit::slack;
		// How long a touch waits for its hero. The client counts its hero busy for 3 s at most while it has
		// no answer (0x4de940), so the answer comes before that wherever the hero is.
		constexpr uint64_t interactHoldMs = 2800;

		// The gap between a hero's and an obelisk's edges, less the ability's range: above 0 is out of reach.
		float InteractionShortfall(const Game::ObjectPtr& hero, const Game::ObjectPtr& target, float range) {
			return glm::distance(hero->GetPosition(), target->GetPosition()) - hero->GetFootprintRadius() -
				target->GetFootprintRadius() - range - interactSlack;
		}
	}

	bool Server::HoldInteraction(const ClientPtr& client, const Game::ObjectPtr& object, const ActionCommandData& command, uint32_t targetId,
		uint32_t predictedId) {
		// The obelisks' abilities are shouldPursue with a range of 1 to 1.5 m: the client sends the touch
		// when the obelisk is clicked and walks its hero there by itself. Answered at once, the server cast
		// the ability from wherever the hero stood, so an obelisk opened from across the room (play test
		// 2026-11-30, touches from 10 and 15 m). The answer now waits for the server's own walk of the hero.
		// INFERRED: the native reply for a touch out of range (a type 8, as for an attack) was not found.
		if (!Game::Config::GetBool(Game::CONFIG_INTERACT_REACH) || !object) {
			return false;
		}
		const auto abilityId = mGame.GetInteractionAbility(object, targetId);
		const auto ability = abilityId ? mGame.GetLua().GetAbility(abilityId) : nullptr;
		const auto target = mGame.GetObjectManager().Get(targetId);
		if (!ability || !target || !ability->ShouldPursue()) {
			return false;
		}
		const float shortfall = InteractionShortfall(object, target, ability->GetRange(1));
		if (shortfall <= 0) {
			return false;
		}
		TraceAction(std::format("held object={} sync={} touch={} cause=reach short={:.1f}", object->GetId(), command.data.unk[0], targetId, shortfall));
		client->mPendingInteraction = PendingInteraction { command, targetId, predictedId, mGame.GetTime() + interactHoldMs };
		return true;
	}

	void Server::UpdatePendingInteraction(const ClientPtr& client) {
		if (!client->mPendingInteraction) {
			return;
		}
		const auto pending = *client->mPendingInteraction;
		const auto& player = client->GetPlayer();
		const auto deployed = player ? player->GetDeployedCharacterObject() : nullptr;
		const auto object = mGame.GetObjectManager().Get(pending.command.data.objectId);
		const auto target = mGame.GetObjectManager().Get(pending.targetId);
		const auto abilityId = object ? mGame.GetInteractionAbility(object, pending.targetId) : 0;
		const auto ability = abilityId ? mGame.GetLua().GetAbility(abilityId) : nullptr;
		if (!player || !object || !target || !ability || (deployed && deployed != object) || object->IsInSquadReserve()) {
			RejectPendingInteraction(client, "touch gone");
			return;
		}
		if (InteractionShortfall(object, target, ability->GetRange(1)) > 0 && mGame.GetTime() < pending.answerAt) {
			return;
		}
		client->mPendingInteraction.reset();
		AnswerInteraction(client, object, pending.command, pending.targetId, pending.predictedId);
	}

	void Server::RejectPendingInteraction(const ClientPtr& client, const std::string& cause) {
		if (!client->mPendingInteraction) {
			return;
		}
		const auto pending = *client->mPendingInteraction;
		client->mPendingInteraction.reset();
		RejectRequest(client, pending.command.data.unk[0], pending.command.data.objectId, cause);
	}

	void Server::OnChainPlayerMsgs(const ClientPtr& client) {
		auto bytesToRead = mInStream.GetNumberOfUnreadBits() / 8;

		uint8_t value;
		Read<uint8_t>(mInStream, value);

		std::cout << "OnChainPlayerMsgs(" << bytesToRead << "): " << (int)value << std::endl;

		switch (bytesToRead) {
			case 1: {
				if (value == 0) {
					SendChainVoteMessages(client, value);
					SendChainVoteMessages(client, 1);
				} else if (value == 2) {
					CashOut(client);
				} else if (value == 4 && Game::Config::GetBool(Game::ConfigKey::CONFIG_LEVEL_END)) {
					OnCashOutRequest(client);
				}
				break;
			}

			case 2: {
				// unknown so far
				break;
			}

			case 6: {
				uint8_t unknown;
				Read<uint8_t>(mInStream, unknown);

				uint32_t squadId;
				Read<uint32_t>(mInStream, squadId);

				// After a won level this is Continue (the same 6 bytes as Deploy, 0x527bf0): the next chain
				// level in this game (docs/campaign.md). Refused (CHAIN_CONTINUE off, no next level, a cap the
				// client would not allow), the client is not left waiting: it cashes out.
				// A second Deploy or Continue once the level is loading or played (a resend): the first one
				// is being served, and a second SetSquad would rebuild the heroes during the load. One in the
				// cash-out or Game Over (a Continue clicked as the countdown cashed out) has no level to go
				// to: PreDungeon cannot follow those states, and SetSquad would rebuild heroes in a dead world.
				const auto deployState = client->GetGameState();
				if (deployState == GameState::PreDungeon || deployState == GameState::Dungeon || deployState == GameState::ChainCashOut ||
					deployState == GameState::GameOver) {
					mGame.GetLua().Trace(std::format("LEVEL deploy ignored client={} squad={} state={}", client->GetId(), squadId,
						static_cast<uint32_t>(client->GetGameState())));
					break;
				}
				if (client->GetGameState() == GameState::ChainVoting && mGame.GetChainData().IsCompleted()) {
					// What PrepareGameStart needs, checked before level 1 is torn down: without it the client
					// would wait on the loading screen for a GamePrepareForStart that never comes.
					const auto& user = client->GetUser();
					if (!client->GetPlayer() || !user || !user->GetSquadById(squadId)) {
						mGame.GetLua().Trace(std::format("LEVEL continue refused client={} squad={} player={} user={} reason=no-squad",
							client->GetId(), squadId, client->GetPlayer() != nullptr, user != nullptr));
						CashOut(client);
						break;
					}
					// INFERRED (a Phylum choice): a refused Continue cashes out rather than leave the client
					// on its loading screen.
					if (!mGame.BeginNextLevel()) {
						mGame.GetLua().Trace(std::format("LEVEL continue refused client={} squad={}", client->GetId(), squadId));
						CashOut(client);
						break;
					}
					mGame.GetLua().Trace(std::format("LEVEL continue client={} squad={}", client->GetId(), squadId));
				}
				PrepareGameStart(client, unknown, squadId);
				break;
			}
		}
	}

	void Server::OnCrystalDragMessage(const ClientPtr& client) {
		const auto& player = client->GetPlayer();
		if (!player) {
			return;
		}

		uint32_t crystalSlot;
		Read<uint32_t>(mInStream, crystalSlot);

		uint32_t moveType;
		Read<uint32_t>(mInStream, moveType);

		uint32_t pickupTime;
		Read<uint32_t>(mInStream, pickupTime);

		uint32_t dropTime;
		Read<uint32_t>(mInStream, dropTime);

		uint32_t unk;
		Read<uint32_t>(mInStream, unk);

		uint32_t newSlot;
		Read<uint32_t>(mInStream, newSlot);

		const auto& creature = player->GetDeployedCharacterObject();
		if (!creature) {
			SendCrystalMessage(client, 3, crystalSlot, 0, Game::Catalyst());
			return;
		}

		const auto& catalyst = player->GetCatalyst(crystalSlot);
		if (!catalyst) {
			SendCrystalMessage(client, 3, crystalSlot, 0, Game::Catalyst());
			return;
		}

		switch (moveType) {
			// Move catalyst out of grid into the world (dropping it on the ground)
			case 0: {
				mGame.DropCatalyst(player, crystalSlot);
				SendCrystalMessage(client, 2, crystalSlot, 0xFFFFFFFF, Game::Catalyst());
				break;
			}

			case 1: {
				SendCrystalMessage(client, 2, crystalSlot, newSlot, Game::Catalyst());
				break;
			}

			// Move catalyst inside the grid
			case 2: {
				if (crystalSlot != newSlot) {
					const auto& otherCatalyst = player->GetCatalyst(newSlot);
					player->SetCatalyst(catalyst, newSlot);
					player->SetCatalyst(otherCatalyst, crystalSlot);
				}
				SendCrystalMessage(client, 2, crystalSlot, newSlot, catalyst);
				break;
			}

			default: {
				SendCrystalMessage(client, 0, 0, 0, Game::Catalyst());
				break;
			}
		}
	}

	void Server::OnLootDropMessage(const ClientPtr& client) {
		const auto& player = client->GetPlayer();
		if (!player) {
			return;
		}
		/*
		uint32_t crystalSlot;
		Read<uint32_t>(mInStream, crystalSlot);

		uint32_t moveType;
		Read<uint32_t>(mInStream, moveType);

		uint32_t pickupTime;
		Read<uint32_t>(mInStream, pickupTime);

		uint32_t dropTime;
		Read<uint32_t>(mInStream, dropTime);

		uint32_t unk;
		Read<uint32_t>(mInStream, unk);

		uint32_t newSlot;
		Read<uint32_t>(mInStream, newSlot);
		*/

		std::cout << "-- LootDropMessage --" << std::endl;
		PrintDebugStream(mInStream);
		std::cout << std::endl << "------------------------" << std::endl;

		// 0x2, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x20, 0x41, 0xbd, 0x17, 0x90, 0x42, 0xbd, 0x17, 0xc4, 0xa, 0xa2, 0x17, 0xc8, 0x1a, 0xc8, 0x11
		// 0xc0, 0x26, 0x89, 0x18, 0x30, 0x28, 0x89, 0x18, 0xc4, 0xa, 0xa2, 0x17

		// SendCrystalMessage(client, crystalData);
		/*
		constexpr MessageID LootDataUpdate = 0x9A;
		constexpr MessageID ServerEvent = 0x9B;
		constexpr MessageID ActionCommandMsgs = 0x9C;
		constexpr MessageID PlayerDamage = 0x9E;
		constexpr MessageID LootSpawned = 0x9F;
		constexpr MessageID LootAcquired = 0xA0;
		*/
	}
	
	void Server::OnDebugPing(const ClientPtr& client) {
		const auto& player = client->GetPlayer();
		if (!player) {
			return;
		}

		uint64_t time;
		Read<uint64_t>(mInStream, time);


#ifdef _WIN32
		std::string timeString(0x20, '\0');
		if (const auto* timePtr = _gmtime64(reinterpret_cast<const __time64_t*>(&time))) {
			strftime(&timeString[0], 0x20, "%H:%M:%S", timePtr);
		} else {
			timeString = std::to_string(time);
		}

		std::cout << "-- DebugPing --" << std::endl;
		std::cout << timeString << ", 0x" << std::hex << time << std::dec << std::endl;
		std::cout << "---------------" << std::endl;
#endif
		

		// Schedule other packets?
		switch (client->GetGameState()) {
			case GameState::Spaceship: {
				auto& gameStateData = client->GetGameStateData();
				gameStateData.state = static_cast<uint32_t>(GameState::ChainVoting);

				// SendChainGame(client, 0);
				break;
			}

			case GameState::ChainVoting: {
				SendChainVoteMessages(client, 0);
				break;
			}

			case GameState::ChainCashOut: {
				// With the level's end on, once, unless the client asked for it already (ChainPlayerMsgs 4).
				if (!Game::Config::GetBool(Game::ConfigKey::CONFIG_LEVEL_END)) {
					SendChainCashOutMessages(client, 1);
				} else if (!mCashOutSent.contains(client->GetId())) {
					SendChainCashOutMessages(client, 0);
				}
				break;
			}

			case GameState::PreDungeon: {
				// SendLabsPlayerUpdate(client, player);
				// SendArenaGameMessages(client);
				// SendReconnectPlayer(client, GameState::Dungeon);
				// SendDebugPing(client);
				break;
			}

			case GameState::Dungeon: {
				// mGame.OnPlayerStart(player);
				// SendChainGame(client, 2);

				// The director's state as it is now, all of it: zero at the level's start, and whatever
				// the hordes and the boss have set for a player who joins later (a boss already dead too;
				// its boss id names an object such a player is never sent, PLAN stage 2a).
				SendDirectorState(client, Game::EncodeDirectorState(mGame.GetDirectorState(), Game::DirectorStateBits::All));

				SendQuickGame(client);
				// SendTutorial(client);
				// SendChainGame(client, 2);

				mGame.OnPlayerStart(player);
				mGame.SwapCharacter(player, 1);
				break;
			}
		}
	}

	void Server::PrepareGameStart(const ClientPtr& client, uint8_t unknown, uint32_t squadId) {
		const auto& player = client->GetPlayer();
		if (!player) {
			// Should never happen.
			return;
		}

		const auto& user = client->GetUser();
		if (!user) {
			// Nope, go away.
			return;
		}

		const auto& squad = user->GetSquadById(squadId);
		if (!squad) {
			// Should not happen.
			return;
		}

		auto& gameStateData = client->GetGameStateData();
		gameStateData.state = static_cast<uint32_t>(GameState::PreDungeon);
		// The vote is over: its countdown with it.
		mVoteTimers.erase(client->GetId());

		player->SetSquad(squad);

		SendGamePrepareForStart(client);
	}

	void Server::SendHelloPlayer(const ClientPtr& client) {
		// Packet size: 0x08
		const auto& guid = mSelf->GetGuidFromSystemAddress(UNASSIGNED_SYSTEM_ADDRESS);

		auto addr = mSelf->GetSystemAddressFromGuid(guid);
		/*
		if (1) { // add check for local
			addr = SystemAddress("127.0.0.1", addr.port);
		}
		*/

		/*
			u8: type
			u8: gameIndex (player id in game)
			u32: ip
			u16: port
		*/

		// uint8_t type = static_cast<uint8_t>(Blaze::GameType::Tutorial);

		// Does this value determine if you are the host?
		uint8_t type = 0; // This makes darkspore log "I AM PLAYER client->mId" internally
		
		BitStream outStream(8);
		outStream.Write(PacketID::HelloPlayer);
		outStream.Write<uint8_t>(type);
		outStream.Write<uint8_t>(client->mId);
		outStream.WriteBits(reinterpret_cast<const uint8_t*>(&addr.binaryAddress), sizeof(addr.binaryAddress) * 8, true);
		outStream.Write(addr.port);

		Send(outStream, client);
	}

	void Server::SendReconnectPlayer(const ClientPtr& client, GameState gameState) {
		if (client->SetGameState(gameState)) {
			BitStream outStream(8);
			outStream.Write(PacketID::ReconnectPlayer);

			Write<uint32_t>(outStream, static_cast<uint32_t>(gameState));

			Send(outStream, client);
		}
	}

	void Server::SendConnected(const ClientPtr& client) {
		// TODO: verify incoming connection

		BitStream outStream(8);
		outStream.Write(PacketID::Connected);

		Send(outStream, client);
	}

	void Server::SendPlayerJoined(const ClientPtr& client) {
		// Packet size: 0x01
		BitStream outStream(8);
		outStream.Write(PacketID::PlayerJoined);
		outStream.Write<uint8_t>(client->mId);

		Send(outStream, client);
	}

	void Server::SendPlayerDeparted(const ClientPtr& client) {
		// Packet size: 0x01
		BitStream outStream(8);
		outStream.Write(PacketID::PlayerDeparted);
		outStream.Write<uint8_t>(client->mId);

		Send(outStream, client);
	}

	void Server::SendPlayerStatusUpdate(const ClientPtr& client, uint8_t playerState) {
		BitStream outStream(8);
		outStream.Write(PacketID::PlayerStatusUpdate);
		outStream.Write<uint8_t>(playerState);

		Send(outStream, client);
	}

	void Server::SendGameState(const ClientPtr& client, const GameStateData& data) {
		// data in here seems to only be used in spectator, dungeon, cinematic, tutorial and some other state

		// arg0 and arg1 is moved to other values in sub_9D79C0

		BitStream outStream(8);
		outStream.Write(PacketID::GameState);

		// Game time
		Write<uint64_t>(outStream, mGame.GetTime());
		// sub_9D79C0 sets these 2 values to +38h and +3Ch

		// Game objective completion time: the HUD clock (0x537ce0 -> simulator+0x10, 0x423130). With the
		// objectives off it stays as before, the time since the instance started.
		const bool objectives = Game::Config::GetBool(Game::ConfigKey::CONFIG_LEVEL_OBJECTIVES);
		Write<uint64_t>(outStream, objectives ? mGame.GetObjectiveTimeMs() : mGame.GetTimeElapsed());
		Write<uint8_t>(outStream, static_cast<uint8_t>(data.state)); // mov [simulator+18h], value2 (default: 0) is this a boolean?
		
		// Game type
		Write<uint32_t>(outStream, static_cast<uint32_t>(data.type));

		// sub_9C16D0 - unused?
		Write<uint32_t>(outStream, 1);			// mov [simulator+3B41Ch], value (default: 0)

		Send(outStream, client);
	}

	void Server::SendGameState() {
		// data in here seems to only be used in spectator, dungeon, cinematic, tutorial and some other state

		// arg0 and arg1 is moved to other values in sub_9D79C0

		// Packet size: 0x19
		BitStream outStream(8);
		outStream.Write(PacketID::GameState);

		// sub_9D7830
		// this is probably double
		Write<double>(outStream, 0.0);
		// Write<uint32_t>(outStream, data.var0);		// mov [eax+30h], value0, an address? used in sub_9D7A70
		// Write<uint32_t>(outStream, data.var1);	// mov [eax+34h], value1, an address?, cmp'd against
		// sub_9D79C0 sets these 2 values to +38h and +3Ch

		// sub_9C1B30(GET), sub_9C1B50(SET) - game objective completion time
		Write<uint64_t>(outStream, mGame.GetTimeElapsed());

		Write<uint8_t>(outStream, static_cast<uint8_t>(GameState::Dungeon)); // mov [simulator+18h], value2 (default: 0)

		// sub_9C16F0
		Write<uint32_t>(outStream, static_cast<uint32_t>(Blaze::GameType::Chain));		// mov [simulator+3B420h], value (default: 0xFFFFFFFF)

		// sub_9C16D0 - unused?
		Write<uint32_t>(outStream, 1);			// mov [simulator+3B41Ch], value (default: 0)

		SendBroadcast(outStream);
	}

	void Server::SendLabsPlayerUpdate(const ClientPtr& client, const Game::PlayerPtr& player) {
		if (!player) {
			return;
		}

		uint16_t updateBits = player->GetUpdateBits();
		if (updateBits == 0) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::LabsPlayerUpdate);

		Write<uint8_t>(outStream, player->GetId());
		Write<uint16_t>(outStream, updateBits);

		// write player
		if (updateBits & labsPlayerBits::PlayerBits) {
			player->WriteReflection(outStream);
		}

		// write characters
		if (updateBits & labsPlayerBits::CharacterMask) {
			for (uint32_t i = 0; i < 3; ++i) {
				if (updateBits & (labsPlayerBits::CharacterBits << i)) {
					player->GetCharacter(i).WriteReflection(outStream);
				}
			}
		}

		// write crystals
		if (updateBits & labsPlayerBits::CrystalMask) {
			for (uint32_t i = 0; i < 9; ++i) {
				if (updateBits & (labsPlayerBits::CrystalBits << i)) {
					player->GetCatalyst(i).WriteReflection(outStream);
				}
			}
		}

		// The unlocked count (field 21) is sent once per change and never again: lost, the client would
		// keep its old count all level and show an unlocked ability locked, or a locked one open that the
		// server then refuses. So an update that carries it goes reliably, as the level's one-shot state.
		const bool carriesUnlockedCount = (updateBits & labsPlayerBits::PlayerBits) && player->HasUnlockedCountUpdate();
		Send(outStream, client, carriesUnlockedCount ? StateReliability : UNRELIABLE);
	}

	void Server::SendDirectorState(const ClientPtr& client, const std::vector<uint8_t>& payload) {
		BitStream outStream(8);
		outStream.Write(PacketID::DirectorState);

		for (const uint8_t byte : payload) {
			Write<uint8_t>(outStream, byte);
		}

		Send(outStream, client, StateReliability);
	}

	void Server::SendPlayerCharacterDeploy(const ClientPtr& client, const Game::PlayerPtr& player, uint32_t creatureIndex) {
		if (!player) {
			return;
		}

		const auto& characterObject = player->GetCharacterObject(creatureIndex);
		if (!characterObject) {
			return;
		}

		// Packet size: 0x09
		BitStream outStream(8);
		outStream.Write(PacketID::PlayerCharacterDeploy);

		Write<uint8_t>(outStream, player->GetId());
		Write<uint32_t>(outStream, creatureIndex);
		Write<uint32_t>(outStream, characterObject->GetId()); // tObjID, object id

		Send(outStream, client, StateReliability);
	}

	void Server::SendObjectCreate(const ClientPtr& client, const Game::ObjectPtr& object) {
		if (!object) {
			return;
		}

		const auto& euler = glm::eulerAngles(object->GetOrientation());

		// Packet data
		BitStream outStream(8);
		outStream.Write(PacketID::ObjectCreate);

		// set object id to 1?
		Write<uint32_t>(outStream, object->GetId());

		// object creation data
		cGameObjectCreateData createData;
		createData.noun = object->GetNounId();
		createData.position = object->GetPosition();
		createData.rotXDegrees = euler.x;
		createData.rotYDegrees = euler.y;
		createData.rotZDegrees = euler.z;
		createData.assetId = object->GetAssetId();
		createData.scale = object->GetScale();
		createData.team = object->GetTeam();
		createData.hasCollision = object->HasCollision();
		createData.playerControlled = object->IsPlayerControlled();

		// write reflection of creation and the object
		createData.WriteReflection(outStream);
		object->WriteReflection(outStream);

		// write update data (same as in ObjectUpdate
		// is the u8 value here "team"?
#if 1
		/*
		Write<uint8_t>(outStream, 0x00);
		Write<uint32_t>(outStream, createData.noun);

		// at u8 (0x19) this makes it crash because it assumes a memory address in the client
		Write<uint32_t>(outStream, 0x00);

		// position?
		Write(outStream, createData.position);
		*/
#else
		for (uint8_t id = 0; id <= 0; ++id) {
			Write<uint8_t>(outStream, id);
			Write<uint32_t>(outStream, createData.noun);
			Write<uint32_t>(outStream, 0x00);

			// position?
			createData.position.WriteTo(outStream);
		}
#endif
		Send(outStream, client, StateReliability);
	}

	void Server::SendObjectUpdate(const ClientPtr& client, const Game::ObjectPtr& object, PacketReliability reliability) {
		if (!object) {
			return;
		}

		// Packet data
		BitStream outStream(8);
		outStream.Write(PacketID::ObjectUpdate);

		Write<uint32_t>(outStream, object->GetId());
		object->WriteReflection(outStream);

		// 0x15 data in loop

		Send(outStream, client, reliability);
	}

	void Server::SendObjectDelete(const ClientPtr& client, const Game::ObjectPtr& object) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::ObjectDelete);

		Write<uint32_t>(outStream, object->GetId());

		Send(outStream, client, StateReliability);
	}

	void Server::SendObjectDelete(const ClientPtr& client, const std::vector<Game::ObjectPtr>& objects) {
		// 100%
		if (objects.empty()) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::ObjectDelete);
		for (auto object : objects) {
			if (object) {
				Write<uint32_t>(outStream, object->GetId());
			}
		}

		Send(outStream, client, StateReliability);
	}

	// Every ActionCommandResponse goes reliably and in order. The client keeps a request pending until its
	// answer (type 1 or 2, 3 s at most: 0x4d5a90, 0x4d5250) and its hero busy until the commit unless a
	// type 4 ends that sooner (0x4d64d0 case 4). Quantum Blink commits 1000 s on (timetorelease 1000) and
	// lets go with its type 4, so one lost type 4 refused every move and request for that long; nothing
	// sends an unreliable packet again (RakNet 3.902 reports no loss of one, NetReport). Ordered, so that a type 4
	// cannot overtake the type 1 it ends: case 4 matches the sync of the action the type 1 set. Darkspin
	// sends everything reliable and ordered, which the client takes.
	constexpr PacketReliability ActionResponseReliability = RELIABLE_ORDERED;

	void Server::SendActionCancel(const ClientPtr& client, uint8_t value, uint32_t otherValue) {
		BitStream outStream(0x38 + 1);
		outStream.Write(PacketID::ActionCommandResponse);

		Write<uint8_t>(outStream, value);
		Write<uint8_t>(outStream, 0x02); // Action type:  Cancel
		
		outStream.SetWriteOffset(bits_to_bytes(0x34 + 1));
		Write<uint32_t>(outStream, otherValue);

		Send(outStream, client, ActionResponseReliability);
	}

	void Server::SendActionCommandResponse(const ClientPtr& client, uint8_t type) {
		BitStream outStream(8);
		outStream.Write(PacketID::ActionCommandResponse);

		// seems like bitflags but only one is accepted at a time.
		Write<uint8_t>(outStream, 0xFF);
		Write<uint8_t>(outStream, type);
		Write<uint8_t>(outStream, 0xAA);
		Write<uint8_t>(outStream, 0xBB);

		// WriteDebugData(outStream, 0x34);

		switch (type) {
			// ability data?
			case 0x01: {
				/*
				byte 0 = arg_0 -> sub_4E21D0 | esi+1Ch | 
				byte 1 = unk
				byte 2 = unk
				byte 3 = unk
				*/

				/*
					Sage abilities
						SupportHealerBasic
						TreeOfLife
						CastEnrage
						SupportHealerSupport
						SupportHealerPassiveModifier
				*/

				Write<uint32_t>(outStream, utils::hash_id("TreeOfLife")); // arg_0 -> sub_9DFB40 (must be a valid object)
				Write<uint32_t>(outStream, 1); // compared to 0
				Write<uint32_t>(outStream, 0);

				auto time = mGame.GetTimeElapsed();
				Write<uint64_t>(outStream, time + 1000); // arg_0 -> sub_9D7A00 (packed as 64 bit)
				Write<uint64_t>(outStream, time + 2000); // arg_0 -> sub_9D7A00_2 (packed as 64 bit)
				Write<uint64_t>(outStream, time + 3000); // arg_0 -> sub_9D7A00_3 (packed as 64 bit)
				Write<uint64_t>(outStream, time + 4000); // arg_0 -> sub_9D7A00_4 (packed as 64 bit)

				Write<uint32_t>(outStream, 0);
				Write<uint32_t>(outStream, 0x123456); // arg_4 -> sub_4E21D0 (sets dword_143FE3C)
				break;
			}

			case 0x02: {
				/*
					if byte_143FD6E == stream[1] {
						byte_143FD6C = 0;
					}

					if byte_143FDE2 == stream[1] {
						byte_143FDE0 = 0;
					}
				*/
				WriteDebugData(outStream, 0x30);
				Write<uint32_t>(outStream, 0x11112222); // dword_143FE3C
				break;
			}

			case 0x04: {
				break;
			}

			case 0x08: {
				// move to position with or without stopping distance
				WriteDebugData(outStream, 0x34);
				break;
			}

			case 0x10:
				// reset value sent to 0x02
				break;
		}

		Send(outStream, client, ActionResponseReliability);
	}

	void Server::SendActionReject(const ClientPtr& client, uint8_t sequence, uint32_t objectId) {
		BitStream outStream(57);
		outStream.Write(PacketID::ActionCommandResponse);

		// Type 2 with the hero at offset 4 and user data 0xffffffff, as Darkspin's Reject sends it.
		// The client drops its prediction for this sequence (the 0x02 case of the response handler).
		Write<uint8_t>(outStream, sequence);
		Write<uint8_t>(outStream, 0x02);
		Write<uint8_t>(outStream, 0x00);
		Write<uint8_t>(outStream, 0x00);
		Write<uint32_t>(outStream, objectId);
		Write<uint32_t>(outStream, 0);
		Write<uint32_t>(outStream, 0);
		for (int i = 0; i < 4; ++i) {
			Write<uint64_t>(outStream, 0);
		}
		Write<uint32_t>(outStream, 0);
		Write<uint32_t>(outStream, 0xFFFFFFFF);

		Send(outStream, client, ActionResponseReliability);
	}

	void Server::SendActionPursuit(const ClientPtr& client, uint8_t sequence, uint32_t objectId) {
		BitStream outStream(57);
		outStream.Write(PacketID::ActionCommandResponse);

		// The layout of the accepted response, with type 0x08 and the hero at offset 4 (as Darkspin sends it).
		Write<uint8_t>(outStream, sequence);
		Write<uint8_t>(outStream, 0x08);
		Write<uint8_t>(outStream, 0x00);
		Write<uint8_t>(outStream, 0x00);
		Write<uint32_t>(outStream, objectId);
		for (int i = 0; i < 6; ++i) {
			Write<uint64_t>(outStream, 0);
		}

		Send(outStream, client, ActionResponseReliability);
	}

	void Server::SendActionAccepted(const ClientPtr& client, const Game::HeroAction::Accepted& reply) {
		// The client reads 0x38 bytes (0x537d90) and takes this for the pending request with the same
		// sync byte (0x4dee10); game/heroaction.h has the fields and where 0x4d64d0 puts them.
		const auto bytes = Game::HeroAction::EncodeAccepted(reply);
		BitStream outStream(1 + bytes.size());
		outStream.Write(PacketID::ActionCommandResponse);
		outStream.Write(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned int>(bytes.size()));
		Send(outStream, client, ActionResponseReliability);
	}

	void Server::SendActionRelease(const ClientPtr& client, uint8_t sequence) {
		// Type 4 (0x4d64d0 case 4), the whole 0x38 bytes as the native server sends it (0x9bdae0).
		const auto bytes = Game::HeroAction::EncodeReleased(sequence);
		BitStream outStream(1 + bytes.size());
		outStream.Write(PacketID::ActionCommandResponse);
		outStream.Write(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned int>(bytes.size()));
		Send(outStream, client, ActionResponseReliability);
	}

	void Server::SendObjectJump(
		const ClientPtr& client, const Game::ObjectPtr& object, const glm::vec3& destination, const glm::vec3& direction,
		float speed, float minJumpHeight, float maxJumpHeight, float rangeToHitMaxJumpHeight
	) {
		BitStream outStream(45);
		outStream.Write(PacketID::ObjectJump);

		Write<uint32_t>(outStream, object->GetId());
		Write(outStream, destination);
		Write(outStream, direction);
		Write(outStream, speed);
		Write(outStream, minJumpHeight);
		Write(outStream, maxJumpHeight);
		Write(outStream, rangeToHitMaxJumpHeight);

		Send(outStream, client);
	}

	void Server::SendObjectTeleport(const ClientPtr& client, const Game::ObjectPtr& object, const glm::vec3& position, const glm::quat& orientation) {
		BitStream outStream(33);
		outStream.Write(PacketID::ObjectTeleport);

		Write<uint32_t>(outStream, object->GetId());
		Write(outStream, position);
		Write(outStream, orientation);

		Send(outStream, client);
	}

	void Server::SendObjectPlayerMove(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Locomotion& locomotionData) {
		// 100%
		BitStream outStream(81);
		outStream.Write(PacketID::ObjectPlayerMove);

		Write<uint32_t>(outStream, object->GetId());
		Write<uint32_t>(outStream, locomotionData.GetGoalFlags());
		Write(outStream, locomotionData.GetGoalPosition());
		Write(outStream, locomotionData.GetFacing());
		Write(outStream, locomotionData.GetExternalLinearVelocity());
		Write(outStream, locomotionData.GetExternalForce());
		Write<float>(outStream, locomotionData.GetAllowedStopDistance());
		Write<float>(outStream, locomotionData.GetDesiredStopDistance());
		Write(outStream, locomotionData.GetTargetPosition());
		Write<uint32_t>(outStream, locomotionData.GetTargetId());

		Send(outStream, client);
	}

	void Server::SendForcePhysicsUpdate(const ClientPtr& client, const Game::ObjectPtr& object) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(41);
		outStream.Write(PacketID::ForcePhysicsUpdate);

		Write(outStream, object->GetId());
		Write(outStream, object->GetPosition());
		Write(outStream, glm::eulerAngles(object->GetOrientation()));
		Write(outStream, object->GetLinearVelocity());

		Send(outStream, client);
	}

	void Server::SendPhysicsChanged(const ClientPtr& client, const Game::ObjectPtr& object, bool hasCollision) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(6);
		outStream.Write(PacketID::PhysicsChanged);

		Write(outStream, object->GetId());
		Write(outStream, hasCollision);

		Send(outStream, client);
	}

	void Server::SendLocomotionDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Locomotion& locomotionData) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::LocomotionDataUpdate);

		Write<uint32_t>(outStream, object->GetId());
		locomotionData.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendLocomotionMove(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Locomotion& locomotionData) {
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::LocomotionDataUpdate);

		Write<uint32_t>(outStream, object->GetId());
		locomotionData.WriteMoveReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendLocomotionDataUnreliableUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const glm::vec3& position) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(0x10);
		outStream.Write(PacketID::LocomotionDataUnreliableUpdate);

		Write<uint32_t>(outStream, object->GetId());
		Write(outStream, position);

		Send(outStream, client);
	}

	void Server::SendAttributeDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::Attributes& attributes) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::AttributeDataUpdate);

		Write<uint32_t>(outStream, object->GetId());
		attributes.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendCombatantDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::CombatantData& combatantData) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::CombatantDataUpdate);

		Write<uint32_t>(outStream, object->GetId());
		combatantData.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendInteractableDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::InteractableData& interactableData) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::InteractableDataUpdate);

		Write<uint32_t>(outStream, object->GetId());
		interactableData.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendAgentBlackboardUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::AgentBlackboard& agentBlackboard) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::AgentBlackboardUpdate);

		Write<uint32_t>(outStream, object->GetId());
		agentBlackboard.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendLootDataUpdate(const ClientPtr& client, const Game::ObjectPtr& object, const Game::LootData& lootData) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::LootDataUpdate);

		Write<uint32_t>(outStream, object->GetId());
		lootData.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendCooldownUpdate(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t id, uint64_t start, uint32_t duration) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::CooldownUpdate);

		Write<uint32_t>(outStream, object->GetId());
		Write<uint32_t>(outStream, id);
		Write<uint32_t>(outStream, 0); // unused
		Write<uint64_t>(outStream, duration);
		Write<uint64_t>(outStream, start);
		Write<uint64_t>(outStream, 0); // not quite sure how this one works yet
		
		Send(outStream, client);
	}

	void Server::SendServerEvent(const ClientPtr& client, const Game::ServerEventBase& serverEvent) {
		// 100%
		BitStream outStream(8);
		outStream.Write(PacketID::ServerEvent);

		serverEvent.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendActionCommandMessages(const ClientPtr& client, const Game::PlayerPtr& player) {
		// 100%
		BitStream outStream(0x38);
		outStream.Write(PacketID::ActionCommandMsgs);

		//

		Send(outStream, client);
	}

	void Server::SendCombatEvent(const ClientPtr& client, const Game::CombatEvent& combatEvent) {
		// 100%
		BitStream outStream(8);
		outStream.Write(PacketID::CombatEvent);

		combatEvent.WriteReflection(outStream);

		Send(outStream, client);
	}

	void Server::SendModifierCreated(const ClientPtr& client, const Game::ObjectPtr& object, const Game::ModifierInstance& modifier) {
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::ModifierCreated);

		Write<uint32_t>(outStream, object->GetId());
		Write<uint32_t>(outStream, modifier.spec.guid);
		Write<uint32_t>(outStream, modifier.id);
		Write<uint32_t>(outStream, modifier.spec.durationMs);
		Write<uint32_t>(outStream, 0); // Overdrive
		Write<uint32_t>(outStream, modifier.stackCount);
		Write<uint64_t>(outStream, modifier.startMs);
		Write<uint32_t>(outStream, 0); // NPC affix asset, for elites
		Write<bool>(outStream, modifier.spec.bound);

		Send(outStream, client);
	}

	void Server::SendModifierUpdated(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t modifierId, uint64_t timestamp, uint32_t stackCount, bool bind) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(0x15);
		outStream.Write(PacketID::ModifierUpdated);

		Write<uint32_t>(outStream, object->GetId());
		Write<uint32_t>(outStream, modifierId);
		Write<uint64_t>(outStream, timestamp); // All bits set keeps the start time the client has
		Write<uint32_t>(outStream, stackCount);
		Write<bool>(outStream, bind);

		Send(outStream, client);
	}

	void Server::SendModifierDeleted(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t modifierId) {
		// 100%
		if (!object) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::ModifierDeleted);

		Write<uint32_t>(outStream, object->GetId());
		Write<uint32_t>(outStream, modifierId);

		Send(outStream, client);
	}

	void Server::SendAnimationState(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t state, uint64_t timestamp, bool overlay, float scale, uint32_t gate) {
		// 0x53a1f0 reads 0x19 bytes; the last is the gate, which it compares with the hero's action sync
		// (game/heroaction.h). The native server's nGameObject animation calls send 0 (0xa01670), its
		// PlayAnimationSequence the request's sync byte (0xa66a50).
		const auto bytes = Game::HeroAction::EncodeAnimationState(object->GetId(), state, timestamp, overlay, scale, gate);
		BitStream outStream(1 + bytes.size());
		outStream.Write(PacketID::SetAnimationState);
		outStream.Write(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned int>(bytes.size()));
		Send(outStream, client);
	}

	void Server::SendObjectGfxState(const ClientPtr& client, const Game::ObjectPtr& object, uint32_t state, uint64_t timestamp) {
		BitStream outStream(8);
		outStream.Write(PacketID::SetObjectGfxState);

		Write<uint32_t>(outStream, object->GetId());
		Write<uint32_t>(outStream, state);
		Write<uint64_t>(outStream, timestamp);

		Send(outStream, client, StateReliability);
	}

	void Server::SendGamePrepareForStart(const ClientPtr& client) {
		if (!client->SetGameState(GameState::PreDungeon)) {
			return;
		}

		/*
			markerSets
				default
				levelshop
				design
				objects
				environment
				plants
				trees
				lights
				VFX
				design_blocks
				ai
				smartobjects
				Audio
				animators
				audio_ambient
				animation_common
				boss_arena_layer

				heat_map_camera
				Affix
				treesA
				treesB
				grass
				animation
				canopy
				Decal
				blobshadows
				Obelisks_1
				Obelisks_2
				Obelisks_3
				smart_objects_1
				smart_objects_2
				smart_objects_3
				AI_Wanderer
				AI_spike_(1-N)(a-c)
				AI_Horde_(1-N)
				PrettyGrass
				AI_Wanderers(A-C)
				designblocks
		*/

		const auto& chainData = mGame.GetChainData();

		// Packet size: 0x10
		BitStream outStream(8);
		outStream.Write(PacketID::GamePrepareForStart);

		bool start = true;
		if (start) {
			// sub_9DB270(_, _, markerset, last_value);

			Write<uint32_t>(outStream, chainData.GetLevel()); // level file
			Write<uint32_t>(outStream, chainData.GetMarkerSet()); // markerset file? (sub_AEAAE0?) // chainData.GetMarkerSet()
			// The mask the client's variant roll tests each markerset's conditions against (0x9d6340's fourth
			// argument); the server's own copy of the roll uses the same constant (game/markersetroll.h).
			Write<uint32_t>(outStream, Game::variantMarkersetMask);
			// 0bABCD | 1 bit per player?

			// level index? must be (>= 0 && <= 72)
			Write<uint32_t>(outStream, chainData.GetLevelIndex());
		} else {
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, chainData.GetLevelIndex());
		}

		Send(outStream, client);
	}

	void Server::SendGameStart(const ClientPtr& client) {
		if (client->GetGameState() != GameState::PreDungeon || !client->SetGameState(GameState::Dungeon)) {
			std::cout << "Could not start game, wrong state." << std::endl;
			return;
		}

		const auto& chainData = mGame.GetChainData();

		// Packet size: 0x04
		BitStream outStream(8);
		outStream.Write(PacketID::GameStart);

		// level index? must be (>= 0 && <= 72)
		Write<uint32_t>(outStream, chainData.GetLevelIndex());

		Send(outStream, client);
	}

	void Server::SendArenaGameMessages(const ClientPtr& client) {
		// Packet size: 0x04
		BitStream outStream(8);
		outStream.Write(PacketID::ArenaGameMsgs);

		GameState gameState = client->GetGameState();
		if (gameState != GameState::PreDungeon) {
			Write<uint8_t>(outStream, static_cast<uint8_t>(gameState));
			switch (gameState) {
				case GameState::PreDungeon:
					// if true: [set state ArenaLobby]
					// else: [set state ArenaRoundResults]
					Write<bool>(outStream, true);
					break;

				case GameState::Observer:
					// same function as SendChainGame with value 2, nothing
					break;

				case GameState::Spectator:
				case GameState::Replay:
					Write<float>(outStream, 1.25f);
					Write<uint32_t>(outStream, 0x00FA); // team score A?
					Write<uint32_t>(outStream, 0x00FB); // team score B?
					break;

				case GameState::Dungeon:
					WriteDebugData(outStream, 0x18);
					break;
			}
		} else {
			// PreDungeon
			
			uint8_t value = 0x09;
			Write<uint8_t>(outStream, value);

			if (value == 0x09) {
				// Read 0x0C bytes

				// used in sub_41BC00, 
				Write<float>(outStream, 1.25f);


				Write<uint32_t>(outStream, 0x00FA); // team score A? +4
				Write<uint32_t>(outStream, 0x00FB); // team score B? +6
			}
		}

		Send(outStream, client);
	}

	void Server::SendChainVoteMessages(const ClientPtr& client, uint8_t value) {
		// Packet size: 0x04
		BitStream outStream(8);
		outStream.Write(PacketID::ChainVoteMsgs);

		/*
			0 = 0x151 bytes of data
			1 = 0x04 bytes of data (show planet info + countdown)
			2 = 0x01 bytes of data (StayInParty + go to CashOut)
		*/

		Write<uint8_t>(outStream, value);
		switch (value) {
			case 0: {
				// No fucking clue what data this is...
				auto& data = mGame.GetChainData();
				// The client's layout with CHAIN_CONTINUE on (game/chainvote.h), else the bytes always sent.
				data.SetClientLayout(mGame.ChainContinueOn());
				// The vote before a run sends the level's own VO (PRE_RUN_VOTE_FROM_LEVEL, docs/campaign.md).
				data.SetLevelVoiceOver(mGame.PreRunVoteFromLevelOn());
				// data.mPlayerAsset = 0x0000000A;

				// data.mEnemyNouns[1] = utils::hash_id("nct_lieu_su_stealther.noun");
				// data.mEnemyNouns[2] = utils::hash_id("nct_lieu_su_stealther_Captain.noun");

				data.WriteTo(outStream);
				break;
			}

			case 1: {
				// The vote's countdown (0x449290 -> 0x527950), the server's (game/votetimer.h): started the
				// first time it is asked for, so asking again does not restart it, and resent by UpdateVotes.
				// 30 s before a run, CHAIN_VOTE_SECONDS after a won level (INFERRED: 150, ChainLevels' unkFloat).
				float secondsUntilDeployment = mGame.PreRunVoteSeconds();
				if (Game::Config::GetBool(Game::ConfigKey::CONFIG_LEVEL_END)) {
					const auto now = mGame.GetTime();
					auto& timer = mVoteTimers[client->GetId()];
					// As before: a countdown over for more than its own length starts again when asked for.
					const bool stale = timer.IsRunning() && now > timer.GetEndMs() + timer.GetLengthMs();
					if (!timer.IsRunning() || stale) {
						const bool between = mGame.GetChainData().IsCompleted();
						// With CHAIN_CONTINUE off the vote after a win counts 30 s, as it always did.
						timer.Start(now, between ? Game::VoteKind::BetweenLevels : Game::VoteKind::PreRun,
							between && mGame.ChainContinueOn() ? mGame.ChainVoteSeconds() : mGame.PreRunVoteSeconds());
					}
					secondsUntilDeployment = timer.RemainingSeconds(now);
				}

				Write<float>(outStream, secondsUntilDeployment);
				break;
			}

			case 2: {
				// Go to cash out.
				bool stayInParty = false;
				Write<bool>(outStream, stayInParty);
				break;
			}
		}

		Send(outStream, client, StateReliability);
	}

	void Server::CashOut(const ClientPtr& client) {
		mVoteTimers.erase(client->GetId());
		// Only the vote after a won level hands the chain's rewards over: a Cash Out [02] anywhere else (a
		// stray or early one in the Dungeon or at the vote before a run) still takes the client to the
		// cash-out screen, as base4 did, but must not use up the chain's one hand-over.
		const auto stateBefore = client->GetGameState();
		const bool atWonVote = stateBefore == GameState::ChainVoting && mGame.GetChainData().IsCompleted();
		SendChainVoteMessages(client, 2);
		if (Game::Config::GetBool(Game::ConfigKey::CONFIG_LEVEL_END)) {
			// 0xA9 2 takes the client to the cash-out state (0x449210). Its data goes when it
			// asks (subtype 4), or else when it answers this DebugPing from there.
			client->SetGameState(GameState::ChainCashOut);
			mCashOutSent.erase(client->GetId());
			// The chain's rewards go to its account (docs/loot.md), whether the player clicked Cash Out,
			// the between-levels countdown ran out or a Continue was refused (docs/campaign.md). A second
			// hand-over in the same chain gives nothing (RewardLedger).
			if (atWonVote) {
				mGame.HandOverRewards(client->GetPlayer());
			} else {
				mGame.GetLua().Trace(std::format("LOOT hand-over client={} skipped=not at the vote after a win state={}", client->GetId(),
					static_cast<uint32_t>(stateBefore)));
			}
			SendDebugPing(client);
		}
	}

	void Server::EndLevel() {
		for (const auto& [_, client] : mClients) {
			client->mPendingBasicAttack.reset();
			client->mPendingSquadRequest.reset();
			client->mPendingInteraction.reset();
			client->mBusyWindow.reset();
			client->mRequestSyncs = Game::RequestSyncs {};
		}
		mCashOutSent.clear();
		mVoteTimers.clear();
	}

	bool Server::VoteTimerActive(Game::VoteKind kind) const {
		return kind == Game::VoteKind::BetweenLevels ? mGame.ChainContinueOn() : mGame.ChainDeployTimeoutOn();
	}

	bool Server::VoteStillOpen(const ClientPtr& client, Game::VoteKind kind) const {
		if (!client) {
			return false;
		}
		const auto state = client->GetGameState();
		const bool completed = mGame.GetChainData().IsCompleted();
		if (kind == Game::VoteKind::BetweenLevels) {
			// LevelComplete puts the client in ChainVoting (instancelevel.cpp).
			return state == GameState::ChainVoting && completed;
		}
		// The pre-run vote: the client has asked for the vote data (the timer exists) and not deployed.
		// INFERRED that it does not tell the server when it leaves the planet screen for the ship, so a
		// player who backs out is still counted as voting (CHAIN_DEPLOY_TIMEOUT is off by default).
		return (state == GameState::Spaceship || state == GameState::ChainVoting) && !completed;
	}

	void Server::UpdateVotes(uint64_t nowMs) {
		std::vector<uint8_t> due;
		std::vector<std::pair<uint8_t, Game::VoteTimeout>> ended;
		for (auto& [id, timer] : mVoteTimers) {
			if (!timer.IsRunning() || !VoteTimerActive(timer.GetKind())) {
				continue;
			}
			if (timer.ResendDue(nowMs)) {
				due.push_back(id);
			}
			const auto action = timer.Expired(nowMs, mGame.ChainVoteTimeoutOn(), mGame.ChainDeployTimeoutOn());
			if (action != Game::VoteTimeout::None) {
				ended.emplace_back(id, action);
			}
		}
		for (const auto id : due) {
			const auto client = GetClient(id);
			const auto it = mVoteTimers.find(id);
			if (client && it != mVoteTimers.end() && VoteStillOpen(client, it->second.GetKind())) {
				SendChainVoteMessages(client, 1);
			}
		}
		for (const auto& [id, action] : ended) {
			const auto client = GetClient(id);
			const auto kind = action == Game::VoteTimeout::CashOut ? Game::VoteKind::BetweenLevels : Game::VoteKind::PreRun;
			if (!VoteStillOpen(client, kind)) {
				continue;
			}
			mGame.GetLua().Trace(std::format("VOTE timeout client={} action={}", id, action == Game::VoteTimeout::CashOut ? "cashout" : "deploy"));
			if (action == Game::VoteTimeout::CashOut) {
				CashOut(client);
			} else if (const auto& user = client->GetUser()) {
				// The squad the vote showed as selected: the account's default PvE squad, else the first.
				auto squad = user->GetSquadById(user->get_account().defaultDeckPveId);
				if (!squad && !user->GetSquads().empty()) {
					squad = user->GetSquads().front();
				}
				if (squad) {
					PrepareGameStart(client, 1, squad->GetId());
				}
			}
		}
	}

	size_t Server::SetMutedForLevelChange(bool muted) {
		mMuted = muted;
		const auto held = mMutedPackets;
		if (!muted) {
			mMutedPackets = 0;
		}
		return held;
	}

	void Server::OnCashOutRequest(const ClientPtr& client) {
		// The client's cash-out state sends subtype 4 when it is entered, right after it registers its
		// 0xAB handler (0x449850; 0x449350 drops the handler on leaving), so this answer is the copy it
		// surely reads. The DebugPing answer (OnDebugPing) usually went first: the block is the same
		// bytes each time, so the second copy is harmless. Subtype 2 has set the state already;
		// setting it again only logged "Invalid state change from ChainCashOut to ChainCashOut".
		if (client->GetGameState() != GameState::ChainCashOut) {
			client->SetGameState(GameState::ChainCashOut);
		}
		SendChainCashOutMessages(client, 0);
	}

	void Server::SendChainCashOutMessages(const ClientPtr& client, uint8_t value) {
		BitStream outStream(8);
		if (Game::Config::GetBool(Game::ConfigKey::CONFIG_LEVEL_END)) {
			// The cash-out state reads only ChainCashOut 0xAB, subtype 0 and then 712 bytes (handler
			// 0x4499d0 -> 0x449410, shown by 0x409f10); other subtypes are drained.
			outStream.Write(PacketID::ChainCashOutMsgs);
			Write<uint8_t>(outStream, 0);
			mGame.GetCashOutData().WriteTo(outStream);
			Send(outStream, client, StateReliability);
			mCashOutSent.insert(client->GetId());
			// Matches the CASHOUT trace lines' digest, so the block sent is the one traced.
			std::cout << std::format("[CASHOUT] sent client={} bytes={} digest={:#010x}", client->GetId(),
				outStream.GetNumberOfBytesUsed(), Game::CashOutDigest(mGame.GetCashOutData().Bytes())) << std::endl;
			return;
		}

		// The old opcode, which the cash-out state never reads.
		outStream.Write(PacketID::ChainVoteMsgs);

		Write<uint8_t>(outStream, value);
		if (value != 0) {
			mGame.GetCashOutData().WriteTo(outStream);
			// WriteDebugData(outStream, 0x2C8);
		}

		Send(outStream, client, StateReliability);
	}

	namespace {
		// Payloads from game/objectivepackets.h are the client's raw bytes, little-endian already.
		void WriteBytes(BitStream& stream, const std::vector<uint8_t>& bytes) {
			if (!bytes.empty()) {
				stream.Write(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned int>(bytes.size()));
			}
		}
	}

	void Server::SendObjectivesInitForLevel(const ClientPtr& client, const std::vector<Game::ObjectiveRecord>& records) {
		// u8 count, then 56-byte records (reader 0x537aa0).
		BitStream outStream(8);
		outStream.Write(PacketID::ObjectivesInitForLevel);
		WriteBytes(outStream, Game::ObjectivePackets::InitForLevel(records));
		Send(outStream, client, StateReliability);
	}

	void Server::SendObjectiveUpdate(const ClientPtr& client, const Game::ObjectiveUpdate& update) {
		// 23 bytes (reader 0x536da0). A player byte the client would write out of bounds with gives no
		// bytes, and then nothing is sent.
		const auto bytes = Game::ObjectivePackets::Updated(update);
		if (bytes.empty()) {
			return;
		}

		BitStream outStream(8);
		outStream.Write(PacketID::ObjectiveUpdated);
		WriteBytes(outStream, bytes);
		Send(outStream, client);
	}

	void Server::SendObjectivesComplete(const ClientPtr& client, const std::vector<Game::ObjectiveRecord>& records, const Game::MedalCounts& medals) {
		// u8 count, the records, then each player's four result bytes (reader 0x536ee0).
		BitStream outStream(8);
		outStream.Write(PacketID::ObjectivesComplete);
		WriteBytes(outStream, Game::ObjectivePackets::Complete(records, medals));
		Send(outStream, client, StateReliability);
	}

	void Server::SendObjectiveAdd(const ClientPtr& client, const Game::ObjectiveRecord& record) {
		// One record, appended (reader 0x537bf0).
		BitStream outStream(8);
		outStream.Write(PacketID::ObjectiveAdd);
		WriteBytes(outStream, Game::ObjectivePackets::Add(record));
		Send(outStream, client, StateReliability);
	}

	void Server::SendPartyMergeComplete(const ClientPtr& client) {
		// This packet also "sends" debug ping automatically
		BitStream outStream(8);
		outStream.Write(PacketID::PartyMergeComplete);

		Write<uint64_t>(outStream, utils::get_unix_time());

		Send(outStream, client);
	}

	void Server::SendReloadLevel(const ClientPtr& client) {
		// 100%
		BitStream outStream(8);
		outStream.Write(PacketID::ReloadLevel);

		// add some sort of callback to reload all objects etc

		Send(outStream, client);
	}

	void Server::SendCrystalMessage(const ClientPtr& client, uint8_t moveType, uint32_t slot, uint32_t newSlot, const Game::Catalyst& catalyst) {
		BitStream outStream(8);
		outStream.Write(PacketID::CrystalMessage);
		
		Write<uint8_t>(outStream, moveType); // ok
		if (moveType == 0) {
			Write<uint32_t>(outStream, newSlot);
			// Write<uint32_t>(outStream, utils::hash_id("AttackSpeedCrystal"));
			Write<uint32_t>(outStream, catalyst.GetNounId());
			Write<uint32_t>(outStream, static_cast<uint32_t>(catalyst.GetRarity())); // ok
			Write<uint32_t>(outStream, static_cast<uint32_t>(catalyst.GetColor())); // ok
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
		} else {
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, 0);
			Write<uint32_t>(outStream, slot);
			Write<uint32_t>(outStream, newSlot);
		}

		
		/* Write<uint32_t>(outStream, moveType);
		Write<uint8_t>(outStream, 0);
		Write<uint32_t>(outStream, 0);
		Write<uint32_t>(outStream, static_cast<uint32_t>(color));
		Write<uint32_t>(outStream, static_cast<uint32_t>(rarity));
		Write<uint32_t>(outStream, slot);
		Write<uint32_t>(outStream, newSlot);
		Write<uint32_t>(outStream, 0); */
		

		Send(outStream, client);
	}

	void Server::SendQuickGame(const ClientPtr& client, uint8_t subtype) {
		BitStream outStream(8);
		outStream.Write(PacketID::QuickGameMsgs);

		// One byte (Dungeon handler 0x451040): 0 fades to the spaceship; others are drained, which is
		// why the 1 sent on every arrival does nothing.
		Write<uint8_t>(outStream, subtype);

		Send(outStream, client);
	}

	void Server::SendChainGame(const ClientPtr& client, uint8_t state) {
		BitStream outStream(8);
		outStream.Write(PacketID::ChainGameMsgs);

		// 9500
		/*
			state:
				0 = unk (fade to black) // [set state ChainVote]
				1 = mission failed // [set state GameOver]
				2 = observer? (seems to do nothing)
		*/
		Write<uint8_t>(outStream, state);

		Send(outStream, client, StateReliability);
	}

	void Server::SendJuggernautGame(const ClientPtr& client) {
		BitStream outStream(8);
		outStream.Write(PacketID::JuggernautGameMsgs);

		uint8_t value = 3;
		Write<uint8_t>(outStream, value);

		if (value == 3) {
			// Values set to cGameUI
			Write<uint8_t>(outStream, 0x00); // ui+2
			Write<uint16_t>(outStream, 0x0001); // ui+4
			Write<uint16_t>(outStream, 0x0002); // ui+6
			Write<uint16_t>(outStream, 0x0003); // ui+8
		} else if (value == 5) {
			// [set state JuggernautResults]
			// client internal
		}

		Send(outStream, client);
	}

	void Server::SendKillRaceGame(const ClientPtr& client) {
		BitStream outStream(8);
		outStream.Write(PacketID::KillRaceGameMsgs);

		uint8_t value = 7;
		Write<uint8_t>(outStream, value);

		if (value == 7) {
			// Values seem completely unused?
			Write<uint32_t>(outStream, 0x00000001); // [eax]
			Write<uint16_t>(outStream, 0x0002); // [eax+4]
			Write<uint8_t>(outStream, 0x03); // [eax+6]
		} else if (value == 9) {
			// [set state KillRaceResults]
			// client internal
		}

		Send(outStream, client);
	}

	void Server::SendCinematic(const ClientPtr& client) {
		BitStream outStream(8);
		outStream.Write(PacketID::CinematicMsgs);

		// 0x08, unknown so far
		Write<uint32_t>(outStream, 9500); // dword_11C61B8, this might be player progress
		Write<uint32_t>(outStream, 10000); // dword_11C61BC

		// 0x0C, object position
		Write<float>(outStream, 100.f); // dword_11C61C0
		Write<float>(outStream, 100.f); // dword_11C61C4
		Write<float>(outStream, 100.f); // dword_11C61C8

		// 0x04, multiplies object position?
		Write<float>(outStream, 1.52f);

		Send(outStream, client);
	}

	void Server::SendTutorial(const ClientPtr& client) {
		BitStream outStream(8);
		outStream.Write(PacketID::TutorialGameMsgs);

		bool unk = true;
		Write<bool>(outStream, unk);

		if (!unk) {
			// send xp
			Write<uint32_t>(outStream, 0);
		}

		Send(outStream, client);
	}

	void Server::SendDebugPing(const ClientPtr& client) {
		// 100%
		BitStream outStream(8);
		outStream.Write(PacketID::DebugPing);

		Write<uint64_t>(outStream, utils::get_unix_time());

		Send(outStream, client, StateReliability);
	}

	void Server::SendTestPacket(const ClientPtr& client, MessageID id, const std::vector<uint8_t>& data) {
		BitStream outStream(8);
		outStream.Write(id);
		for (auto byte : data) {
			outStream.Write(byte);
		}
		Send(outStream, client);
	}
}
