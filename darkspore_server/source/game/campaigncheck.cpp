// Include
#include "campaigncheck.h"

#include "chainlevels.h"
#include "chainvote.h"
#include "config.h"
#include "gamemanager.h"
#include "instance.h"
#include "levelencounters.h"
#include "levelexit.h"
#include "levelobjectives.h"
#include "leveldestructibles.h"
#include "lua.h"
#include "markersetroll.h"
#include "modifiersystem.h"
#include "objectmanager.h"
#include "object.h"
#include "passivemodifiers.h"
#include "catalyst.h"
#include "noun.h"
#include "preparedlevel.h"
#include "cashout.h"
#include "gameroster.h"

#include "raknet/client.h"
#include "raknet/server.h"
#include "sporenet/user.h"
#include "xpaward.h"
#include "lootroll.h"
#include "sporenet/part.h"
#include "sporenet/rewards.h"
#include "sporenet/storagefile.h"
#include "sporenet/instance.h"
#include <pugixml.hpp>
#include <cstdlib>

#include "raknet/types.h"
#include "utils/casepath.h"
#include "utils/functions.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <format>
#include <set>
#include <map>
#include <algorithm>
#include <optional>
#include <sstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

// Game
namespace Game {
	namespace {
		class Campaign {
			public:
				explicit Campaign(std::ostream& report) : mReport(report) {}

				void RunShort() {
					CheckChainTableMatchesData();
					CheckVoteLayouts();
					CheckTimedEventFiresOnce();
					CheckTimedEventDiesWithItsWorld();
					CheckFirstLevelPreparedAsBefore();
					CheckFirstLevelMachinesByTheClientPlates();
					CheckFirstLevelMachinesFollowTheClientDraw();
					CheckVoteAfterFirstLevelNamesTheNext();
					CheckVoteWithoutUnlimitedIsTheEngineCap();
					CheckRepeatVisitPreparedFromLevelConfig();
					CheckContinueLoadsTheNextLevelClean();
					CheckContinueRebuildsTheExit();
					CheckRefusedContinueCashesOut();
					CheckCashOutWithContinueOn();
					CheckContinueWithAiMobs();
					CheckVoteTimeoutCashesOut();
					CheckChainCashOutCreditsBothLevels();
					CheckStrayCashOutKeepsTheRewards();
					CheckLeaveCommitsTheRewards();
					CheckAccountCopySave();
					CheckVoteCountdownResent();
					CheckPreRunVoteWaitsByDefault();
					CheckVoteTimingWithContinueOff();
					CheckContinueAfterReturnToShip();
					CheckSecondMissionIsAFreshGame();
					CheckLoginAndLogoutLeaveTheirGames();
					CheckCashOutRaisesChainProgression();
					CheckProgressionOnlyCashOutRaisesIt();
					CheckLostRunKeepsWonProgression();
					CheckQuitAfterContinueKeepsWonProgression();
					CheckMapRoomStartVoteIsTheLevels();
					CheckFirstLevelPreRunVoteAsBefore();
					CheckTutorialJobStartsItsHorde(3, "nTutorial_CatalystUnlock", "tutorial-catalyst-job-starts-its-horde");
					CheckTutorialJobStartsItsHorde(5, "nTutorial_OverdriveUnlock", "tutorial-overdrive-job-starts-its-horde");
				}

			private:
				void Report(std::string_view name, bool good, const std::string& details) {
					mReport << "MODIFIER " << name << (good ? " good " : " wrong ") << details << "\n";
					mReport.flush();
				}

				// The level table is the game's own chain: 72 entries, 6-1 and 6-2 the data's way round, 7-1
				// loadable, every name a Level the server has, and 1-1's id and seed exactly as before.
				void CheckChainTableMatchesData() {
					const auto& chain = ChainLevels::Game();
					size_t missing = 0;
					std::string missingNames;
					for (uint32_t index = 0; index <= ChainLevels::maxIndex; ++index) {
						const auto name = chain.LevelName(index);
						const auto path = utils::find_path_ignoring_case("data/serverdata/level/" + std::string(name) + ".Level.xml");
						if (name.empty() || path.empty()) {
							++missing;
							missingNames += std::format(" {}:{}", index, name);
						}
					}

					RakNet::ChainVoteData first;
					first.SetLevelByIndex(1);
					const bool firstSame = first.GetLevel() == utils::hash_id("zelems_1.Level") &&
						first.GetMarkerSet() == utils::hash_id("zelems_1_ai_1.Markerset") && first.GetLevelIndex() == 1;

					RakNet::ChainVoteData seventh;
					seventh.SetLevelByIndex(25);
					const bool seventhLoads = seventh.GetLevelIndex() == 25 && seventh.GetLevel() == utils::hash_id("cryos_1.Level") &&
						seventh.GetDifficultyName() == "7-1";

					RakNet::ChainVoteData past;
					past.SetLevelByIndex(200);
					const bool clamped = past.GetLevelIndex() == 72 && !past.GetName().empty();

					const bool good = chain.Count() == 72 && chain.LevelName(21) == "scaldron_2" && chain.LevelName(22) == "scaldron_1" &&
						chain.LevelName(25) == "cryos_1" && chain.LevelName(0) == ChainLevels::tutorialLevel && missing == 0 && firstSame &&
						seventhLoads && clamped;
					Report("campaign-chain-table-matches-data", good,
						std::format("count={} 21={} 22={} 25={} 0={} missingLevels={}{} firstSame={} seventhLoads={} pastClamped={}",
							chain.Count(), chain.LevelName(21), chain.LevelName(22), chain.LevelName(25), chain.LevelName(0), missing,
							missingNames, firstSame, seventhLoads, clamped));
				}

				static std::vector<uint8_t> VoteBytes(const RakNet::ChainVoteData& vote) {
					RakNet::BitStream stream(8);
					vote.WriteTo(stream);
					const auto* data = reinterpret_cast<const uint8_t*>(stream.GetData());
					return std::vector<uint8_t>(data, data + stream.GetNumberOfBytesUsed());
				}

				template<typename T>
				static T At(const std::vector<uint8_t>& bytes, size_t offset) {
					T value {};
					if (offset + sizeof(T) <= bytes.size()) {
						std::memcpy(&value, bytes.data() + offset, sizeof(T));
					}
					return value;
				}

				// The vote data in both layouts. Key off: the bytes Phylum always wrote (the written offsets of
				// base4's WriteTo, which is unchanged). Key on: the same bytes before a run; after a win the
				// client's layout, with a next level and a cap the client lets Continue through.
				void CheckVoteLayouts() {
					RakNet::ChainVoteData vote;
					vote.SetLevelByIndex(1);
					const uint32_t zelems1 = utils::hash_id("zelems_1.Level");
					const uint32_t captain = utils::hash_id("ZelemSpecialHaster_Captain.Noun");
					const uint32_t agent = utils::hash_id("NomadSpacetimeAgent.Noun");
					const uint32_t fmv2 = utils::hash_id("fmv_02_zelems.vp6");
					const uint32_t fmv3 = utils::hash_id("fmv_03_nocturna.vp6");
					const uint32_t reinfect = utils::hash_id("vo_ship_flow_reinfect_zelems");

					vote.SetClientLayout(false);
					const auto offRun = VoteBytes(vote);
					const bool offRunBase4 = offRun.size() == 0x151 && At<uint32_t>(offRun, 0x00) == zelems1 && At<uint32_t>(offRun, 0x04) == 1 &&
						At<uint32_t>(offRun, 0x08) == 0 && At<float>(offRun, 0x0C) == 1800000.f && At<uint8_t>(offRun, 0x10) == 0 &&
						At<uint32_t>(offRun, 0x11) == utils::hash_id("VerdanthBasicMelee.Noun") && At<uint32_t>(offRun, 0x29) == captain &&
						At<uint32_t>(offRun, 0x2D) == agent && At<uint32_t>(offRun, 0x39) == 0 && At<uint32_t>(offRun, 0x3D) == fmv2 &&
						At<uint32_t>(offRun, 0x45) == reinfect && At<uint32_t>(offRun, 0x49) == 0 && At<uint32_t>(offRun, 0xD9) == 0 &&
						At<uint32_t>(offRun, 0xDD) == fmv3 && At<uint32_t>(offRun, 0xE9) == zelems1 && At<uint32_t>(offRun, 0xED) == 10;

					// Key on, the vote before a run is still base4's, byte for byte.
					vote.SetClientLayout(true);
					const auto onRun = VoteBytes(vote);
					const bool onRunSame = onRun == offRun;

					vote.SetCompleted(true);
					vote.SetProgression(1);
					vote.SetClientLayout(false);
					const auto offWon = VoteBytes(vote);
					// base4 after a win: minor and major difficulty where the client reads the next level, cap 0.
					const bool offWonBase4 = At<uint32_t>(offWon, 0x00) == 1 && At<uint32_t>(offWon, 0x04) == 1 &&
						At<float>(offWon, 0x08) == 900000.f && At<uint8_t>(offWon, 0x10) == 1 && At<uint32_t>(offWon, 0x31) == 4 &&
						At<uint32_t>(offWon, 0x49) == 0 && At<uint32_t>(offWon, 0x51) == 1 && At<uint8_t>(offWon, 0x75) == 0 &&
						At<uint32_t>(offWon, 0x76) == 10 && ClientForcesCashOut(At<uint32_t>(offWon, 0x49), At<uint8_t>(offWon, 0x10));

					const uint32_t zelems3 = utils::hash_id("zelems_3.Level");
					vote.SetNextLevel(2, zelems3, { 1, 2, 3, 4, 5, 6 }, { 7, 8 }, 5);
					vote.SetClientLayout(true);
					const auto onWon = VoteBytes(vote);
					const bool onWonLayout = onWon.size() == 0x151 && At<uint32_t>(onWon, 0x00) == zelems3 && At<uint32_t>(onWon, 0x04) == 2 &&
						At<uint32_t>(onWon, 0x08) == 0 && At<uint8_t>(onWon, 0x10) == 1 && At<uint32_t>(onWon, 0x11) == 1 &&
						At<uint32_t>(onWon, 0x25) == 6 && At<uint32_t>(onWon, 0x29) == 7 && At<uint32_t>(onWon, 0x2D) == 8 &&
						At<uint32_t>(onWon, 0x31) == 0 && At<uint32_t>(onWon, 0x45) == 0 && At<uint32_t>(onWon, 0x49) == 5 &&
						At<uint32_t>(onWon, 0x51) == 1 && At<uint8_t>(onWon, 0x75) == 0 && At<uint32_t>(onWon, 0x76) == 10 &&
						At<uint32_t>(onWon, 0xE9) == zelems1 && !ClientForcesCashOut(At<uint32_t>(onWon, 0x49), At<uint8_t>(onWon, 0x10));

					// 2-3 (zelems_2) is the first entry with a VO: the vote before it plays reinfect_zelems.
					vote.SetNextLevel(7, utils::hash_id("zelems_2.Level"), {}, {}, 5);
					const auto toSeven = VoteBytes(vote);
					const bool voiceOver = At<uint32_t>(toSeven, 0x45) == reinfect;

					Report("campaign-vote-layouts", offRunBase4 && onRunSame && offWonBase4 && onWonLayout && voiceOver,
						std::format("offBeforeRunIsBase4={} onBeforeRun={} offAfterWinIsBase4={} onAfterWin={} voiceOverBefore2-3={}", offRunBase4,
							onRunSame, offWonBase4, onWonLayout, voiceOver));
				}

				// An offline instance of its own (no socket): CreateGame, CreateWorld, StartOffline.
				struct OfflineGame {
					InstancePtr game;
					std::shared_ptr<std::vector<std::string>> packets;
				};
				static OfflineGame MakeGame(const std::string& userName) {
					OfflineGame offline;
					offline.game = GameManager::CreateGame();
					offline.packets = std::make_shared<std::vector<std::string>>();
					offline.game->CreateWorld();
					auto packets = offline.packets;
					offline.game->StartOffline(std::make_shared<SporeNet::User>(userName), [packets](std::string_view packet) {
						packets->emplace_back(packet);
					});
					return offline;
				}

				static double LuaNumber(Lua& lua, const char* name) {
					sol::state_view state(lua.GetState());
					const sol::object value = state[name];
					return value.is<double>() ? value.as<double>() : -1.0;
				}

				// AddEvent's callback runs once, on the game thread, from the server task its scheduler task queued.
				void CheckTimedEventFiresOnce() {
					auto offline = MakeGame("campaign-events");
					auto& lua = offline.game->GetLua();
					lua.Initialize();
					lua.LoadBuffer("CampaignEventCalls = 0\nCampaignEventId = AddEvent(function() CampaignEventCalls = CampaignEventCalls + 1 end, 50)");
					const auto pendingAfterAdd = lua.GetEvents().Size();
					std::this_thread::sleep_for(std::chrono::milliseconds(150));
					offline.game->GetServer().RunTasksForCheck();
					const auto calls = LuaNumber(lua, "CampaignEventCalls");
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					offline.game->GetServer().RunTasksForCheck();
					const auto callsLater = LuaNumber(lua, "CampaignEventCalls");
					Report("lua-timed-event-fires-once", pendingAfterAdd == 1 && calls == 1 && callsLater == 1 && lua.GetEvents().Size() == 0,
						std::format("pendingAfterAdd={} calls={} callsLater={} pendingAfter={}", pendingAfterAdd, calls, callsLater, lua.GetEvents().Size()));
					GameManager::RemoveGame(offline.game->GetId());
				}

				// A world torn down before its event fires: the scheduler's task still runs, its server task
				// finds no callback, nothing is called and nothing crashes. The server task outlives the Lua
				// state here on purpose (the world's Lua is gone, its server is not), as in a level change.
				void CheckTimedEventDiesWithItsWorld() {
					auto offline = MakeGame("campaign-events-2");
					auto& game = *offline.game;
					game.GetLua().Initialize();
					game.GetLua().LoadBuffer("CampaignEventCalls = 0\nAddEvent(function() CampaignEventCalls = CampaignEventCalls + 1 end, 200)");
					auto other = MakeGame("campaign-events-3");
					auto& otherLua = other.game->GetLua();
					otherLua.Initialize();
					otherLua.LoadBuffer("CampaignEventCalls = 0");
					const auto pending = game.GetLua().GetEvents().Size();
					// What a level change does to the Lua: its callbacks dropped, a new state in its place, so
					// the old generation's task must be a no-op on the new one.
					game.GetLua().GetEvents().Clear();
					const auto oldGeneration = game.GetLua().GetEvents().Generation();
					std::this_thread::sleep_for(std::chrono::milliseconds(300));
					game.GetServer().RunTasksForCheck();
					const auto calls = LuaNumber(game.GetLua(), "CampaignEventCalls");
					// A task naming the first world's generation, run against another world's Lua.
					other.game->FireLuaEvent(oldGeneration, 1);
					const auto otherCalls = LuaNumber(otherLua, "CampaignEventCalls");
					Report("lua-timed-event-dies-with-its-world", pending == 1 && calls == 0 && otherCalls == 0,
						std::format("pending={} calls={} otherWorldCalls={}", pending, calls, otherCalls));
					GameManager::RemoveGame(offline.game->GetId());
					GameManager::RemoveGame(other.game->GetId());
				}

				// A chain level started as Blaze and the client start one, offline: the chain data set as
				// CreateGame sets it, LoadLevel, the world, the offline client, and (playerStart) OnPlayerStart,
				// which runs the scripts, the director, the objectives, as the client's DebugPing answer does.
				struct CampaignGame {
					InstancePtr game;
					std::shared_ptr<std::vector<std::string>> packets;
					std::shared_ptr<std::vector<std::pair<uint8_t, std::vector<uint8_t>>>> bytes;
					std::shared_ptr<std::vector<std::string>> trace;
					SporeNet::UserPtr user;
					bool loaded = false;

					PlayerPtr Player() const { return game->GetPlayerByIndex(0); }
					~CampaignGame() {
						if (game) {
							// A game GameManager removed (its last player left) has no Lua left.
							if (!game->IsStoppedForCheck()) {
								game->GetLua().SetTraceObserver({});
							}
							GameManager::RemoveGame(game->GetId());
						}
					}
				};

				// blazePlayer: made as ResetDedicatedServer makes a game (GameManager::CreateGameFor, that persona in
				// it); user: that account again (a second mission of the same player) instead of a new one.
				std::unique_ptr<CampaignGame> StartLevel(uint32_t index, const Instance::CampaignKeys& keys, const std::string& userName,
					bool playerStart, uint32_t progression = 0, uint32_t fuelTanks = 1, const std::string& gap = {},
					std::optional<int64_t> blazePlayer = std::nullopt, SporeNet::UserPtr user = nullptr) {
					auto run = std::make_unique<CampaignGame>();
					run->game = blazePlayer ? GameManager::CreateGameFor(*blazePlayer) : GameManager::CreateGame();
					run->packets = std::make_shared<std::vector<std::string>>();
					run->bytes = std::make_shared<std::vector<std::pair<uint8_t, std::vector<uint8_t>>>>();
					run->trace = std::make_shared<std::vector<std::string>>();
					auto& game = *run->game;
					game.SetCampaignKeysForCheck(keys);

					auto& chain = game.GetChainData();
					chain.SetLevelByIndex(index);
					chain.SetStarLevel(0);
					chain.SetCompleted(false);
					run->loaded = game.LoadLevel();

					auto trace = run->trace;
					game.SetLuaTrace(tracePath, gap.empty() ? gapPath : gap, [trace](const std::string& line) { trace->push_back(line); });
					game.CreateWorld();

					if (user) {
						run->user = std::move(user);
					} else {
						run->user = std::make_shared<SporeNet::User>(userName);
						if (blazePlayer) {
							run->user->get_account().id = *blazePlayer;
						}
						run->user->get_account().chainProgression = progression;
						run->user->get_account().unlockFuelTanks = fuelTanks;
						run->user->ResetSquads();
					}
					auto packets = run->packets;
					game.StartOffline(run->user, [packets](std::string_view packet) { packets->emplace_back(packet); });
					auto bytes = run->bytes;
					game.ObservePacketBytes([bytes](uint8_t id, const std::vector<uint8_t>& data) { bytes->emplace_back(id, data); });

					if (playerStart && run->loaded) {
						if (const auto player = run->Player()) {
							game.OnPlayerStart(player);
						}
					}
					return run;
				}

				// The last packet of this id that went out, its bytes after the id.
				static std::vector<uint8_t> LastBytes(const CampaignGame& run, RakNet::PacketID id, std::optional<uint8_t> subtype = std::nullopt) {
					for (auto it = run.bytes->rbegin(); it != run.bytes->rend(); ++it) {
						if (it->first == static_cast<uint8_t>(id) && (!subtype || (!it->second.empty() && it->second[0] == *subtype))) {
							return it->second;
						}
					}
					return {};
				}

				// The level's end as RETURN TO SHIP brings it: the boss dead, then LevelComplete.
				static void WinLevel(CampaignGame& run) {
					auto& game = *run.game;
					game.OnBossDead();
					game.CompleteLevel();
				}

				// The client in the vote asks for its data (ChainPlayerMsgs [00]): 0xA9 subtype 0 and 1.
				static std::vector<uint8_t> AskForVote(CampaignGame& run) {
					run.game->GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 0 });
					auto bytes = LastBytes(run, RakNet::PacketID::ChainVoteMsgs, 0);
					// Without the subtype byte: the 0x151 bytes of the vote data.
					if (!bytes.empty()) {
						bytes.erase(bytes.begin());
					}
					return bytes;
				}

				static std::string NounName(uint32_t id) {
					const auto noun = id ? NounDatabase::Instance().Get(id) : nullptr;
					return noun ? noun->GetName() : std::format("{:#x}", id);
				}

				// 1-1 prepared as LoadLevel did it: the pool's draws are exactly ChooseLevelPool's and
				// AllocateSections' on the instance's stream, no more (the leader has a stream of its own), and
				// the data gives 1-1's captain, agent and four spawn points.
				void CheckFirstLevelPreparedAsBefore() {
					auto probe = GameManager::CreateGame();
					probe->GetChainData().SetLevelByIndex(1);
					DefaultDirectorRandom stream = probe->GetDirectorRandomForCheck();
					DefaultDirectorRandom reference = stream;
					const auto prepared = probe->PrepareLevel(1, true, stream, stream.GetSeed());
					bool sameDraws = false;
					bool sameNouns = false;
					if (prepared) {
						Level level;
						level.Load("1-1", "zelems_1");
						const auto firstTime = ChooseLevelPool(probe->GetDirectorEntries(level.GetFirstTimeConfig().GetMinions()),
							probe->GetDirectorEntries(level.GetFirstTimeConfig().GetSpecials()), 1, reference);
						AllocateSections(firstTime, DefaultSectionBuckets(), 1, reference);
						sameDraws = true;
						for (int i = 0; i < 4; ++i) {
							sameDraws = sameDraws && stream.Below(1000000) == reference.Below(1000000);
						}
						sameNouns = true;
						for (uint32_t i = 0; i < directorLevelPoolSize; ++i) {
							sameNouns = sameNouns && prepared->nouns[i] == (i < firstTime.minions.size() ? firstTime.minions[i].noun : 0) &&
								prepared->nouns[i + 3] == (i < firstTime.specials.size() ? firstTime.specials[i].noun : 0);
						}
					}
					std::string nouns;
					if (prepared) {
						for (const auto noun : prepared->nouns) {
							nouns += " " + NounName(noun);
						}
					}
					const bool good = prepared && sameDraws && sameNouns && NounName(prepared->leader) == "ZelemSpecialHaster_Captain.Noun" &&
						NounName(prepared->agent) == "NomadSpacetimeAgent.Noun" && prepared->spawnPoints.size() == 4 && prepared->firstVisit;
					Report("campaign-first-level-prepared-as-before", good,
						std::format("prepared={} sameDraws={} sameNouns={} leader={} agent={} spawnPoints={} prepareMs={} nouns:{}", prepared.has_value(),
							sameDraws, sameNouns, prepared ? NounName(prepared->leader) : "-", prepared ? NounName(prepared->agent) : "-",
							prepared ? prepared->spawnPoints.size() : 0, prepared ? prepared->prepareMs : 0, nouns));
					GameManager::RemoveGame(probe->GetId());
				}

				// 1-1 started as the client starts it. MARKERSET_CLIENT_ROLL: the server's variant markersets are the
				// ones the client rolls from the seed it was sent (GamePrepareForStart: hash("zelems_1_ai_1.Markerset"),
				// mask 1): AI_SpikeB2c, Obelisk_2, Smart_Objects_2 and Ai_Horde_1, as notes5/machines/tools/roll_all.py
				// works out from the client's own assets. LEVEL_DESTRUCTIBLES: the 25 machines of zelems_1_design and
				// zelems_1_Smart_Objects_2 (marker ids from the server's markerset files, listed by
				// notes5/structures/candidates.txt) are made, at their markers, without collision, AI or area queries,
				// each sent to the client with its "alive" state; every island plate the client draws from those two
				// sets has one within 5 m; none comes from Smart_Objects_1 or _3.
				void CheckFirstLevelMachinesByTheClientPlates() {
					constexpr const char* rollName = "level-1-1-variants-are-the-client-roll";
					constexpr const char* machinesName = "level-1-1-machines-stand-by-the-client-plates";
					auto run = StartLevel(1, {}, "campaign-machines", false);
					auto& game = *run->game;
					Deploy(*run);
					Arrive(*run);
					Run(*run, 600);
					if (!run->loaded) {
						Report(rollName, false, "1-1 did not load");
						Report(machinesName, false, "1-1 did not load");
						return;
					}

					// The roll.
					const auto& chosen = game.ChooseMarkersets();
					const auto has = [&chosen](const std::string& name) {
						return std::find(chosen.begin(), chosen.end(), name) != chosen.end();
					};
					const std::vector<std::string> expected { "zelems_1_AI_SpikeB2c.Markerset", "zelems_1_Obelisk_2.Markerset",
						"zelems_1_Smart_Objects_2.Markerset", "zelems_1_Ai_Horde_1.Markerset" };
					const std::vector<std::string> others { "zelems_1_AI_SpikeB2.Markerset", "zelems_1_AI_SpikeB2b.Markerset", "zelems_1_Obelisk_1.Markerset",
						"zelems_1_Obelisk_3.Markerset", "zelems_1_Smart_Objects_1.Markerset", "zelems_1_Smart_Objects_3.Markerset",
						"zelems_1_Ai_Horde_2.Markerset", "zelems_1_Ai_Horde_4.Markerset" };
					const bool expectedChosen = std::all_of(expected.begin(), expected.end(), has);
					const bool othersLeft = std::none_of(others.begin(), others.end(), has);
					std::string picks;
					for (const auto& name : chosen) {
						if (std::find(expected.begin(), expected.end(), name) != expected.end() || std::find(others.begin(), others.end(), name) != others.end()) {
							picks += " " + name;
						}
					}
					const auto prepare = LastBytes(*run, RakNet::PacketID::GamePrepareForStart);
					const bool seedSent = prepare.size() >= 16 && At<uint32_t>(prepare, 4) == utils::hash_id("zelems_1_ai_1.Markerset") &&
						At<uint32_t>(prepare, 4) == game.GetChainData().GetMarkerSet() && At<uint32_t>(prepare, 8) == 1;
					Report(rollName, expectedChosen && othersLeft && seedSent,
						std::format("expectedChosen={} othersLeft={} seedSent={} seed={:#010x} picks:{}", expectedChosen, othersLeft, seedSent,
							prepare.size() >= 8 ? At<uint32_t>(prepare, 4) : 0, picks));

					// The machines.
					const auto& level = game.GetLevelForCheck();
					std::map<uint32_t, std::pair<MarkerPtr, std::string>> markers;
					std::vector<MarkerPtr> plates;
					std::vector<MarkerPtr> otherPlates;
					for (const char* set : { "zelems_1_design.Markerset", "zelems_1_Smart_Objects_1.Markerset", "zelems_1_Smart_Objects_2.Markerset",
						"zelems_1_Smart_Objects_3.Markerset" }) {
						Markerset markerset;
						if (!level.GetMarkerset(set, markerset)) {
							continue;
						}
						const bool shown = std::string(set) == "zelems_1_design.Markerset" || std::string(set) == "zelems_1_Smart_Objects_2.Markerset";
						for (const auto& marker : markerset.GetMarkers()) {
							markers[marker->GetId()] = { marker, set };
							if (marker->GetNounName() == "island_plinth.Noun") {
								(shown ? plates : otherPlates).push_back(marker);
							}
						}
					}
					const std::set<uint32_t> expectedIds {
						// zelems_1_design
						2329878994, 791622351, 461695783, 1638777685, 681949905, 3987586432,
						// zelems_1_Smart_Objects_2
						1237090009, 3352690090, 1463747045, 920416153, 1648392236, 3743343279, 286139560, 3921318771, 1215368360, 551216296,
						2005805274, 736960976, 1445786999, 3755593008, 1081824967, 257767820, 3824834784, 2304119043, 717924078 };
					const std::set<std::string> expectedNouns { "DEST_prefab_islands_instrument_scitech_3.Noun", "DEST_prefab_islands_instrument_scitech_11.Noun",
						"DEST_prefab_islands_instrument_scitech_11_noShadow.Noun", "DEST_prefab_islands_instrument_scitech_7.Noun",
						"DEST_prefab_islands_instrument_scitech_7_noShadow.Noun" };

					std::set<uint32_t> createdIds;
					std::set<uint32_t> gfxAlive;
					// What else each machine is sent (shown, not judged): the attribute block its NPC class gives
					// it (Object::Initialize) and its agent blackboard.
					std::set<uint32_t> attributeIds;
					std::set<uint32_t> blackboardIds;
					for (const auto& [id, bytes] : *run->bytes) {
						if (id == static_cast<uint8_t>(RakNet::PacketID::ObjectCreate) && bytes.size() >= 4) {
							createdIds.insert(At<uint32_t>(bytes, 0));
						}
						if (id == static_cast<uint8_t>(RakNet::PacketID::SetObjectGfxState) && bytes.size() >= 8 && At<uint32_t>(bytes, 4) == utils::hash_id("alive")) {
							gfxAlive.insert(At<uint32_t>(bytes, 0));
						}
						if (id == static_cast<uint8_t>(RakNet::PacketID::AttributeDataUpdate) && bytes.size() >= 4) {
							attributeIds.insert(At<uint32_t>(bytes, 0));
						}
						if (id == static_cast<uint8_t>(RakNet::PacketID::AgentBlackboardUpdate) && bytes.size() >= 4) {
							blackboardIds.insert(At<uint32_t>(bytes, 0));
						}
					}

					std::set<uint32_t> madeMarkers;
					std::vector<glm::vec3> made;
					size_t fromOthers = 0;
					size_t misplaced = 0;
					size_t wrongNoun = 0;
					size_t notSent = 0;
					size_t notAlive = 0;
					size_t notScenery = 0;
					size_t foundByArea = 0;
					size_t sentAttributes = 0;
					size_t sentBlackboard = 0;
					float maxHealth = -1.f;
					float health = -1.f;
					for (const auto& object : game.GetObjectManager().GetActiveObjects()) {
						if (!object->GetNoun() || object->GetNoun()->GetType() != NounType::DestructibleOrnament) {
							continue;
						}
						madeMarkers.insert(object->GetMarkerId());
						sentAttributes += attributeIds.contains(object->GetId()) ? 1 : 0;
						sentBlackboard += blackboardIds.contains(object->GetId()) ? 1 : 0;
						if (object->GetMarkerId() == 3352690090) {
							maxHealth = object->GetMaxHealth();
							health = object->GetHealth();
						}
						made.push_back(object->GetPosition());
						const auto it = markers.find(object->GetMarkerId());
						if (it == markers.end() || !expectedIds.contains(object->GetMarkerId())) {
							++fromOthers;
						} else if (glm::distance(it->second.first->GetPosition(), object->GetPosition()) > 0.01f) {
							++misplaced;
						}
						wrongNoun += expectedNouns.contains(object->GetNoun()->GetName()) ? 0 : 1;
						notSent += object->IsCreated() && createdIds.contains(object->GetId()) ? 0 : 1;
						notAlive += gfxAlive.contains(object->GetId()) ? 0 : 1;
						notScenery += object->IsLevelScenery() && !object->HasCollision() && object->GetAI() == nullptr &&
							// Health only when they can break (LEVEL_BREAKABLES).
							object->HasCombatantData() == Config::GetBool(ConfigKey::CONFIG_LEVEL_BREAKABLES) ? 0 : 1;
						for (const auto& found : game.GetObjectManager().GetObjectsInRadius(BoundingSphere(object->GetPosition(), 3.f), {})) {
							foundByArea += found == object ? 1 : 0;
						}
					}
					size_t platesWithout = 0;
					for (const auto& plate : plates) {
						const bool near = std::any_of(made.begin(), made.end(), [&plate](const glm::vec3& at) {
							return glm::distance(at, plate->GetPosition()) <= 5.f;
						});
						platesWithout += near ? 0 : 1;
					}
					size_t otherPlatesAlone = 0;
					for (const auto& plate : otherPlates) {
						const bool near = std::any_of(made.begin(), made.end(), [&plate](const glm::vec3& at) {
							return glm::distance(at, plate->GetPosition()) <= 5.f;
						});
						otherPlatesAlone += near ? 0 : 1;
					}
					const bool sameSet = madeMarkers == expectedIds;
					const auto* destructibles = game.GetDestructibles();
					const bool once = destructibles && destructibles->GetMade().size() == made.size() && Count(*run, "LEVEL destructibles made=") == 1;
					Report(machinesName, sameSet && made.size() == 25 && fromOthers == 0 && misplaced == 0 && wrongNoun == 0 && notSent == 0 &&
						notAlive == 0 && notScenery == 0 && foundByArea == 0 && platesWithout == 0 && plates.size() == 19 && once,
						std::format("made={} sameMarkers={} fromOtherVariants={} misplaced={} wrongNoun={} notSent={} notAlive={} notScenery={} "
							"foundByAreaQuery={} plates={} platesWithoutMachine={} otherVariantPlatesWithout={}/{} madeOnce={} sentAttributes={} "
							"sentBlackboard={} regulatorMaxHealth={} regulatorHealth={}", made.size(), sameSet,
							fromOthers, misplaced, wrongNoun, notSent, notAlive, notScenery, foundByArea, plates.size(), platesWithout, otherPlatesAlone,
							otherPlates.size(), once, sentAttributes, sentBlackboard, maxHealth, health));
				}

				// LEVEL_DESTRUCTIBLES makes the machines of the markersets the client loads, not of the server's own
				// pick (Instance::ClientDrawnMarkersets). Two 1-1 runs with DIRECTOR_FORCE_MARKERSETS naming
				// zelems_1_Smart_Objects_1, so the server places that variant's objects while the client still
				// draws Smart_Objects_2's plates: with MARKERSET_CLIENT_ROLL on, the machines are still the 25 of
				// zelems_1_design and Smart_Objects_2; with it off too (the rollback for a wrong roll) the server
				// cannot tell which variant the client drew and makes only zelems_1_design's 6, whose plates the
				// client always draws. Neither run makes one of Smart_Objects_1's 16.
				void CheckFirstLevelMachinesFollowTheClientDraw() {
					constexpr const char* name = "level-1-1-machines-follow-the-client-draw";
					const std::set<uint32_t> design { 2329878994, 791622351, 461695783, 1638777685, 681949905, 3987586432 };
					const std::set<uint32_t> smartObjects2 { 1237090009, 3352690090, 1463747045, 920416153, 1648392236, 3743343279, 286139560,
						3921318771, 1215368360, 551216296, 2005805274, 736960976, 1445786999, 3755593008, 1081824967, 257767820, 3824834784,
						2304119043, 717924078 };
					struct Outcome {
						bool loaded = false;
						bool serverTookForced = false;
						std::set<uint32_t> made;
						size_t fromSmartObjects1 = 0;
					};
					const auto runWith = [this](bool clientRoll) {
						const auto keptRoll = Config::Get(ConfigKey::CONFIG_MARKERSET_CLIENT_ROLL);
						const auto keptForce = Config::Get(ConfigKey::CONFIG_DIRECTOR_FORCE_MARKERSETS);
						Config::Set(ConfigKey::CONFIG_MARKERSET_CLIENT_ROLL, clientRoll ? "true" : "false");
						Config::Set(ConfigKey::CONFIG_DIRECTOR_FORCE_MARKERSETS, "zelems_1_Smart_Objects_1.Markerset");
						Outcome outcome;
						{
							auto run = StartLevel(1, {}, clientRoll ? "campaign-machines-forced" : "campaign-machines-own-roll", false);
							Deploy(*run);
							Arrive(*run);
							Run(*run, 600);
							outcome.loaded = run->loaded;
							auto& game = *run->game;
							const auto& chosen = game.ChooseMarkersets();
							const auto has = [&chosen](const char* set) { return std::find(chosen.begin(), chosen.end(), set) != chosen.end(); };
							outcome.serverTookForced = has("zelems_1_Smart_Objects_1.Markerset") && !has("zelems_1_Smart_Objects_2.Markerset");
							std::set<uint32_t> smartObjects1;
							Markerset markerset;
							if (game.GetLevelForCheck().GetMarkerset("zelems_1_Smart_Objects_1.Markerset", markerset)) {
								for (const auto& marker : markerset.GetMarkers()) {
									smartObjects1.insert(marker->GetId());
								}
							}
							for (const auto& object : game.GetObjectManager().GetActiveObjects()) {
								if (object->GetNoun() && object->GetNoun()->GetType() == NounType::DestructibleOrnament) {
									outcome.made.insert(object->GetMarkerId());
									outcome.fromSmartObjects1 += smartObjects1.contains(object->GetMarkerId()) ? 1 : 0;
								}
							}
						}
						Config::Set(ConfigKey::CONFIG_MARKERSET_CLIENT_ROLL, keptRoll);
						Config::Set(ConfigKey::CONFIG_DIRECTOR_FORCE_MARKERSETS, keptForce);
						return outcome;
					};

					const auto forced = runWith(true);
					const auto ownRoll = runWith(false);
					std::set<uint32_t> drawn = design;
					drawn.insert(smartObjects2.begin(), smartObjects2.end());
					const bool forcedGood = forced.loaded && forced.serverTookForced && forced.made == drawn && forced.fromSmartObjects1 == 0;
					const bool ownRollGood = ownRoll.loaded && ownRoll.serverTookForced && ownRoll.made == design && ownRoll.fromSmartObjects1 == 0;
					Report(name, forcedGood && ownRollGood,
						std::format("forced: loaded={} serverPick=Smart_Objects_1:{} made={} clientDrawn={} fromSmartObjects1={} | clientRollOff: "
							"loaded={} serverPick=Smart_Objects_1:{} made={} designOnly={} fromSmartObjects1={}", forced.loaded, forced.serverTookForced,
							forced.made.size(), forced.made == drawn, forced.fromSmartObjects1, ownRoll.loaded, ownRoll.serverTookForced,
							ownRoll.made.size(), ownRoll.made == design, ownRoll.fromSmartObjects1));
				}

				// With CHAIN_CONTINUE on, the vote after 1-1 names 1-2 and preloads its own pool, leader and
				// agent, with cap 5 (CHAIN_UNLIMITED); preparing it took no draw from 1-1's stream.
				void CheckVoteAfterFirstLevelNamesTheNext() {
					Instance::CampaignKeys keys;
					keys.chainContinue = true;
					auto run = StartLevel(1, keys, "campaign-vote", true);
					auto& game = *run->game;
					const DefaultDirectorRandom before = game.GetDirectorRandomForCheck();
					WinLevel(*run);
					const DefaultDirectorRandom after = game.GetDirectorRandomForCheck();
					const auto& next = game.GetNextLevel();
					const auto vote = AskForVote(*run);

					bool poolNamed = next.has_value() && vote.size() == 0x151;
					for (uint32_t i = 0; poolNamed && i < 6; ++i) {
						poolNamed = At<uint32_t>(vote, 0x11 + 4 * i) == next->nouns[i];
					}
					const bool good = run->loaded && vote.size() == 0x151 && At<uint32_t>(vote, 0x00) == utils::hash_id("zelems_3.Level") &&
						At<uint32_t>(vote, 0x04) == 2 && At<uint8_t>(vote, 0x10) == 1 && At<uint32_t>(vote, 0x49) == 5 &&
						At<uint32_t>(vote, 0xE9) == utils::hash_id("zelems_1.Level") && poolNamed &&
						NounName(At<uint32_t>(vote, 0x29)) == "ZelemSpecialOne_Captain.Noun" && NounName(At<uint32_t>(vote, 0x2D)) == "NomadSpacetimeAgent.Noun" &&
						next && next->leader == At<uint32_t>(vote, 0x29) && !ClientForcesCashOut(At<uint32_t>(vote, 0x49), At<uint8_t>(vote, 0x10));
					Report("campaign-vote-after-1-1-names-1-2", good,
						std::format("loaded={} bytes={} next={:#x} index={} won={} cap={} finished={:#x} pool={} leader={} agent={} prepareMs={}", run->loaded,
							vote.size(), At<uint32_t>(vote, 0x00), At<uint32_t>(vote, 0x04), At<uint8_t>(vote, 0x10), At<uint32_t>(vote, 0x49),
							At<uint32_t>(vote, 0xE9), poolNamed, NounName(At<uint32_t>(vote, 0x29)), NounName(At<uint32_t>(vote, 0x2D)),
							next ? next->prepareMs : 0));

					// Copies only: neither the check nor the comparison uses the instance's stream.
					DefaultDirectorRandom beforeCopy = before;
					DefaultDirectorRandom afterCopy = after;
					bool same = true;
					for (int i = 0; i < 4; ++i) {
						same = same && beforeCopy.Below(1000000) == afterCopy.Below(1000000);
					}
					const bool ownSeed = next && next->stream && next->stream->GetSeed() == NextLevelSeed(before.GetSeed(), 2);
					Report("campaign-prepare-leaves-the-level-stream", same && ownSeed,
						std::format("sameNextDraws={} nextSeed={} ownSeed={}", same, next && next->stream ? next->stream->GetSeed() : 0, ownSeed));
				}

				// CHAIN_UNLIMITED off: the cap is the account's Ship Engine Upgrade, 1 for the check user (as for
				// the user's own account), which the client reads as a forced Cash Out after one level won.
				void CheckVoteWithoutUnlimitedIsTheEngineCap() {
					Instance::CampaignKeys keys;
					keys.chainContinue = true;
					keys.unlimited = false;
					auto run = StartLevel(1, keys, "campaign-engine", false, 0, 1);
					WinLevel(*run);
					const auto vote = AskForVote(*run);
					const auto cap = At<uint32_t>(vote, 0x49);
					Report("campaign-vote-after-1-1-without-unlimited", vote.size() == 0x151 && cap == 1 && At<uint32_t>(vote, 0x04) == 2 &&
						ClientForcesCashOut(cap, At<uint8_t>(vote, 0x10)),
						std::format("bytes={} cap={} won={} index={} forcesCashOut={}", vote.size(), cap, At<uint8_t>(vote, 0x10), At<uint32_t>(vote, 0x04),
							ClientForcesCashOut(cap, At<uint8_t>(vote, 0x10))));
				}

				// A player who has been past 1-2 (chain_progression 24) wins 1-1: 1-2 is a repeat visit, so the
				// next level is prepared from its levelConfig (0x9fc445's rule), not its firstTimeConfig. The
				// vote's six enemies are all levelConfig's.
				void CheckRepeatVisitPreparedFromLevelConfig() {
					auto run = StartLevel(1, ContinueOn(), "campaign-repeat", false, 24, 1);
					auto& game = *run->game;
					const bool repeat = !game.IsFirstVisit(2);
					WinLevel(*run);
					const auto vote = AskForVote(*run);

					Level level;
					const bool loaded = level.Load("1-2", "zelems_3");
					std::set<uint32_t> levelConfig;
					std::set<uint32_t> firstTime;
					for (const auto* classes : { &level.GetConfig().GetMinions(), &level.GetConfig().GetSpecials() }) {
						for (const auto& entry : game.GetDirectorEntries(*classes)) {
							levelConfig.insert(entry.noun);
						}
					}
					for (const auto* classes : { &level.GetFirstTimeConfig().GetMinions(), &level.GetFirstTimeConfig().GetSpecials() }) {
						for (const auto& entry : game.GetDirectorEntries(*classes)) {
							firstTime.insert(entry.noun);
						}
					}
					size_t voted = 0;
					size_t fromLevelConfig = 0;
					size_t onlyFirstTime = 0;
					std::string nouns;
					for (uint32_t i = 0; i < 6; ++i) {
						const auto noun = At<uint32_t>(vote, 0x11 + i * 4);
						if (noun == 0) {
							continue;
						}
						++voted;
						fromLevelConfig += levelConfig.contains(noun) ? 1 : 0;
						onlyFirstTime += firstTime.contains(noun) && !levelConfig.contains(noun) ? 1 : 0;
						nouns += " " + NounName(noun);
					}
					const bool configsDiffer = levelConfig != firstTime;
					Report("campaign-repeat-visit-prepared-from-levelconfig", loaded && repeat && At<uint32_t>(vote, 0x04) == 2 && voted > 0 &&
						fromLevelConfig == voted && onlyFirstTime == 0,
						std::format("repeatVisit={} index={} voted={} fromLevelConfig={} onlyFirstTime={} configsDiffer={} nouns=[{}]", repeat,
							At<uint32_t>(vote, 0x04), voted, fromLevelConfig, onlyFirstTime, configsDiffer, nouns));
				}

				// The client deploys a squad from the vote (ChainPlayerMsgs [01][01][squad]): PrepareGameStart's
				// SetSquad and GamePrepareForStart. The check user's squads have no creatures, so the check's own
				// heroes are given then, as the boss arena check gives them.
				static void Deploy(CampaignGame& run, bool fromVote = true) {
					auto& server = run.game->GetServer();
					if (fromVote) {
						// The state the real client is in at the vote before a run: Spaceship, as
						// OnNewIncomingConnection leaves it; its DebugPing answer there does not change it.
						EnterShip(run);
						server.HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 0 });
					}
					const uint32_t squad = run.user->GetSquads().empty() ? 0 : run.user->GetSquads().front()->GetId();
					server.HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 1, 1, static_cast<uint8_t>(squad), static_cast<uint8_t>(squad >> 8),
						static_cast<uint8_t>(squad >> 16), static_cast<uint8_t>(squad >> 24) });
					GiveHeroes(run);
				}

				// The offline client as a connection leaves it (Server::OnNewIncomingConnection), then the
				// DebugPing it answers in the ship (Server::OnDebugPing's Spaceship case).
				static void EnterShip(CampaignGame& run) {
					auto& server = run.game->GetServer();
					if (const auto client = server.GetClient(uint8_t { 0 }); client && client->GetGameState() != GameState::Spaceship) {
						client->SetGameState(GameState::Spaceship);
					}
					server.HandleOfflinePacket(RakNet::PacketID::DebugPing, std::vector<uint8_t>(8, 0));
				}

				static void GiveHeroes(CampaignGame& run) {
					const auto player = run.Player();
					if (!player) {
						return;
					}
					const std::array<const char*, 3> nouns { "PC_SN_Tank.Noun", "PC_EL_Rogue.Noun", "PC_SN_Tank.Noun" };
					for (uint32_t i = 0; i < nouns.size(); ++i) {
						Character character;
						character.SetNoun(utils::hash_id(nouns[i]));
						character.SetMaxHealth(200.f);
						character.SetHealth(200.f);
						character.SetMaxMana(200.f);
						character.SetMana(200.f);
						player->SetCharacter(std::move(character), i);
					}
				}

				// The client loads the level and answers the DebugPing from the Dungeon: status 2, 4 and 8
				// (GameStart, the level clock), then the answer (DirectorState, QuickGame, OnPlayerStart, the deploy).
				static void Arrive(CampaignGame& run) {
					auto& server = run.game->GetServer();
					for (const uint32_t status : { 2u, 4u, 8u }) {
						std::vector<uint8_t> bytes(8, 0);
						std::memcpy(bytes.data(), &status, 4);
						const float progress = 1.f;
						std::memcpy(bytes.data() + 4, &progress, 4);
						server.HandleOfflinePacket(RakNet::PacketID::PlayerStatusUpdate, bytes);
					}
					server.HandleOfflinePacket(RakNet::PacketID::DebugPing, std::vector<uint8_t>(8, 0));
				}

				static void Run(CampaignGame& run, int milliseconds) {
					for (int waited = 0; waited < milliseconds; waited += 20) {
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
						run.game->Update();
						run.game->GetServer().RunTasksForCheck();
					}
				}

				size_t Count(const CampaignGame& run, std::string_view prefix, size_t from = 0) const {
					size_t count = 0;
					for (size_t i = from; i < run.trace->size(); ++i) {
						count += (*run.trace)[i].starts_with(prefix) ? 1 : 0;
					}
					return count;
				}

			public:
				// Every campaign level the server has, each in a fresh instance, started as the client starts
				// one: the vote, the deploy, the loading statuses, the DebugPing answer. Good when it can start;
				// what it needs that the server lacks is listed, not failed.
				void RunLevels() {
					std::vector<uint32_t> indices;
					// PHYLUM_CHECK_LEVELS_MAX (check runs only): only the levels up to this index, for a quick run
					// while working on one check. Unset: all of them.
					const char* mostValue = std::getenv("PHYLUM_CHECK_LEVELS_MAX");
					// Anything that is no number from 1 up counts as unset.
					const int mostGiven = mostValue && *mostValue ? std::atoi(mostValue) : 0;
					const uint32_t most = mostGiven >= 1 ? static_cast<uint32_t>(mostGiven) : 24u;
					for (uint32_t index = 1; index <= std::min(most, 24u); ++index) {
						indices.push_back(index);
					}
					if (mostGiven < 1) {
						for (const uint32_t index : { 0u, 25u, 48u, 72u }) {
							indices.push_back(index);
						}
					}
					for (const uint32_t index : indices) {
						CheckLevelStarts(index);
					}
				}

			private:
				// Markersets a Level names that neither the server data nor the client's packages have (by hashed
				// name, notes4/campaign/levels.md and research-client/levels-client.md): infinity_4 (5-4) names
				// infinity_4_plants, which is in neither.
				static bool MarkersetAbsentFromTheGame(const std::string& name) {
					static const std::set<std::string> absent { "infinity_4_plants.markerset", "infinity_4_plants" };
					std::string lower = name;
					std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					return absent.contains(lower);
				}

				void CheckLevelStarts(uint32_t index) {
					const auto& chain = ChainLevels::Game();
					const std::string name(chain.LevelName(index));
					const std::string verdict = std::format("campaign-level-{:02}-{}-starts", index, name);
					const std::string gap = std::format("script-campaign-missing-{:02}.txt", index);
					std::filesystem::remove(gap);

					std::ostringstream console;
					auto* consoleBuffer = std::cout.rdbuf(console.rdbuf());
					const auto started = utils::get_milliseconds();
					auto run = StartLevel(index, {}, std::format("campaign-level-{}", index), false, 0, 1, gap);
					auto& game = *run->game;
					Deploy(*run);
					Arrive(*run);
					Run(*run, 600);
					const auto startMs = utils::get_milliseconds() - started;

					// The boss fight, started by hand: its leader is rolled and must be the prepared one.
					auto* encounters = game.GetEncounters();
					auto summary = encounters ? encounters->Summarize() : LevelEncounters::Summary {};
					const size_t overridesBefore = Count(*run, "HORDE leader override");
					bool bossStarted = false;
					if (encounters && summary.bossMarker) {
						bossStarted = encounters->ActivateHordeSpawn(encounters->GetTriggerOf(summary.bossMarker));
						Run(*run, 200);
						summary = encounters->Summarize();
					}
					const bool leaderPrepared = summary.bossLeader != 0 && summary.bossLeader == game.GetPreparedLeader();
					const bool rollDiffered = Count(*run, "HORDE leader override") > overridesBefore;
					std::cout.rdbuf(consoleBuffer);
					const std::string log = console.str();
					std::cout << log;

					// What the level has.
					const auto& level = game.GetLevelForCheck();
					// A markerset is missing when its file did not load (Level keeps an empty one for it). One the
					// game's own data lacks on both sides (the client's packages too, notes4/campaign/levels.md)
					// is reported apart and does not fail the level: the original shipped it so.
					size_t missingMarkersets = 0;
					std::string missingNames;
					size_t absentInGame = 0;
					std::string absentNames;
					size_t tunnels = 0;
					size_t teleporters = 0;
					size_t destructibles = 0;
					size_t exits = 0;
					for (const auto& entry : level.GetMarkersetEntries()) {
						Markerset markerset;
						if (!level.GetMarkerset(entry.name, markerset) || !markerset.IsLoaded()) {
							if (MarkersetAbsentFromTheGame(entry.name)) {
								++absentInGame;
								absentNames += " " + entry.name;
							} else {
								++missingMarkersets;
								missingNames += " " + entry.name;
							}
							continue;
						}
						for (const auto& marker : markerset.GetMarkers()) {
							const auto noun = marker->GetNounName();
							tunnels += noun.find("TunnelTeleporter") != std::string::npos ? 1 : 0;
							teleporters += marker->GetTeleporterData() && noun.find("TunnelTeleporter") == std::string::npos ? 1 : 0;
							destructibles += noun.starts_with("DEST_") || noun.starts_with("dest_") ? 1 : 0;
							exits += noun.starts_with("LevelExitPoint") ? 1 : 0;
						}
					}
					const auto& spawner = game.GetDirectorSpawnerForCheck();
					const auto& vote = game.GetChainData();
					size_t poolNouns = 0;
					for (uint32_t i = 0; i < 6; ++i) {
						poolNouns += vote.GetEnemyNoun(i) != 0 ? 1 : 0;
					}
					const auto records = game.GetObjectiveRecords();
					size_t errors = 0;
					std::istringstream lines(log);
					for (std::string line; std::getline(lines, line);) {
						errors += line.find("rror") != std::string::npos || line.find("failed:") != std::string::npos ? 1 : 0;
					}
					size_t playerGaps = 0;
					std::string gapNames;
					{
						std::ifstream gaps(gap);
						for (std::string line; std::getline(gaps, line);) {
							if (line.find("nPlayer") != std::string::npos && gapNames.find(line.substr(0, 60)) == std::string::npos) {
								++playerGaps;
								gapNames += " " + line.substr(0, 60);
							}
						}
					}
					// LEVEL_DESTRUCTIBLES: every DestructibleOrnament marker of the markersets the client loads made,
					// sent and given its graphics state; DEST_ markers the server cannot make are listed.
					size_t destructiblesExpected = 0;
					for (const auto& set : game.ClientDrawnMarkersets()) {
						Markerset markerset;
						if (level.GetMarkerset(set, markerset)) {
							for (const auto& marker : markerset.GetMarkers()) {
								const auto noun = NounDatabase::Instance().Get(marker->GetNoun());
								destructiblesExpected += noun && noun->GetType() == NounType::DestructibleOrnament ? 1 : 0;
							}
						}
					}
					if (!Config::GetBool(ConfigKey::CONFIG_LEVEL_DESTRUCTIBLES)) {
						destructiblesExpected = 0;
					}
					size_t destructiblesMade = 0;
					size_t destructiblesUnsent = 0;
					size_t destructiblesMissing = 0;
					size_t destructiblesOtherType = 0;
					std::string destructiblesMissingNames;
					if (const auto* made = game.GetDestructibles()) {
						for (const auto& entry : made->GetMade()) {
							const auto object = game.GetObjectManager().Get(entry.objectId);
							++destructiblesMade;
							destructiblesUnsent += object && object->IsCreated() && (entry.gfxState == 0 || entry.gfxSent) ? 0 : 1;
						}
						for (const auto& [noun, count] : made->GetSelection().missingNouns) {
							destructiblesMissing += count;
							destructiblesMissingNames += " " + noun;
						}
						for (const auto& [_, count] : made->GetSelection().otherTypes) {
							destructiblesOtherType += count;
						}
					}
					const bool destructiblesGood = destructiblesMade == destructiblesExpected && destructiblesUnsent == 0;

					const bool positive = Count(*run, "SPAWN object=") > 0;
					const bool inDungeon = [&] {
						const auto client = game.GetServer().GetClient(uint8_t { 0 });
						return client && client->GetGameState() == GameState::Dungeon;
					}();

					const bool good = run->loaded && game.GetNavMesh() && game.GetPlayerSpawnpointCountForCheck() > 0 && missingMarkersets == 0 &&
						// The tutorial (index 0, not a chain level) is scripted: it has no director points.
						(index == 0 || (spawner.GetWanderPointCount() + spawner.GetSpikeSetCount()) > 0) && poolNouns > 0 && summary.bosses == 1 && bossStarted &&
						leaderPrepared && !records.empty() && errors == 0 && positive && inDungeon && destructiblesGood;
					Report(verdict, good,
						std::format("loaded={} navmesh={} spawnPoints={} missingMarkersets={}{} absentInGame={}{} wander={} spikeSets={} poolNouns={} hordes={} bosses={} "
							"bossStarted={} leader={} leaderIsPrepared={} rollDiffered={} objectives={} errors={} spawnTraced={} inDungeon={} "
							"tunnels={} teleporters={} exits={} destructibles={} destructiblesMade={}/{} destructiblesUnsent={} destructiblesMissingNoun={}{} "
							"destructiblesOtherType={} scaldronStages={} nPlayerGaps={}{} startMs={}",
							run->loaded, game.GetNavMesh() != nullptr, game.GetPlayerSpawnpointCountForCheck(), missingMarkersets, missingNames,
							absentInGame, absentNames, spawner.GetWanderPointCount(), spawner.GetSpikeSetCount(), poolNouns, summary.hordes, summary.bosses, bossStarted,
							NounName(summary.bossLeader), leaderPrepared, rollDiffered, records.size(), errors, positive, inDungeon, tunnels,
							teleporters, exits, destructibles, destructiblesMade, destructiblesExpected, destructiblesUnsent, destructiblesMissing,
							destructiblesMissingNames, destructiblesOtherType,
							ChainLevels::World(index) % 6 == 0 && ChainLevels::Stage(index) > 0 && name.starts_with("scaldron"),
							playerGaps, gapNames, startMs));

					// The tutorial is scripted: no horde group, no destructibles.
					if (index != 0) {
						CheckLevelHordeRuns(*run, index, name, gap);
						CheckLevelStructuresBreak(*run, index, name, gap);
						CheckLevelTunnelsWork(*run, index, name);
						CheckLevelMachinesObjective(*run, index, name);
					}
				}

				// The gap file's lines (the globals and requires the level's scripts asked for and the server lacks).
				static std::set<std::string> GapLines(const std::string& gap) {
					std::set<std::string> lines;
					std::ifstream file(gap);
					for (std::string line; std::getline(file, line);) {
						lines.insert(line);
					}
					return lines;
				}

				static std::string NewGaps(const std::set<std::string>& before, const std::string& gap) {
					std::string added;
					for (const auto& line : GapLines(gap)) {
						if (!before.contains(line)) {
							added += " " + line;
						}
					}
					return added;
				}

				static size_t CountIn(const CampaignGame& run, std::string_view text, size_t from) {
					size_t count = 0;
					for (size_t i = from; i < run.trace->size(); ++i) {
						count += (*run.trace)[i].find(text) != std::string::npos ? 1 : 0;
					}
					return count;
				}

				static size_t ConsoleErrors(const std::string& log) {
					size_t errors = 0;
					std::istringstream lines(log);
					for (std::string line; std::getline(lines, line);) {
						errors += line.find("rror") != std::string::npos || line.find("failed:") != std::string::npos ? 1 : 0;
					}
					return errors;
				}

				// HORDE_EVERY_LEVEL gives every campaign level a horde (game/markersetroll.h). Its trigger, with the deployed
				// hero put in it, closes the markerset's doors (the cage), turns its gates on and registers its spawners;
				// "Horde incoming!" comes and the waves follow, each killed here as it spawns (AI_MOBS is off in this suite);
				// at the end the doors open and the gates go off. No script error, no callback the server lacks, no new gap.
				void CheckLevelHordeRuns(CampaignGame& run, uint32_t index, const std::string& name, const std::string& gap) {
					const std::string verdict = std::format("campaign-level-{:02}-{}-horde-runs", index, name);
					auto& game = *run.game;
					auto* encounters = game.GetEncounters();
					const auto summary = encounters ? encounters->Summarize() : LevelEncounters::Summary {};
					const auto player = run.Player();
					const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
					const uint32_t marker = summary.hordeMarkers.empty() ? 0 : summary.hordeMarkers.front();
					const auto* spec = marker ? encounters->GetTriggers().Get(encounters->GetTriggerOf(marker)) : nullptr;
					const auto* horde = marker ? encounters->GetEncounter(marker) : nullptr;
					std::string chosen;
					for (const auto& set : game.ChooseMarkersets()) {
						chosen += set.find("orde") != std::string::npos ? " " + set : "";
					}
					if (!spec || !horde || !hero) {
						Report(verdict, false, std::format("hordes={} hero={} seed={} hordeMarkersets={}", summary.hordes, hero != nullptr,
							game.GetChainData().GetMarkerSet(), chosen));
						return;
					}

					std::ostringstream console;
					auto* consoleBuffer = std::cout.rdbuf(console.rdbuf());
					const size_t from = run.trace->size();
					const auto gapsBefore = GapLines(gap);
					const auto started = utils::get_milliseconds();

					hero->SetPosition(spec->area.GetCenter());
					for (int waited = 0; waited < 6000 && !horde->IsStarted(); waited += 100) {
						Run(run, 100);
					}
					const bool begun = horde->IsStarted();
					const auto closed = encounters->CountParts(marker);
					const size_t spawners = horde->GetSpawners().size();
					const bool banner = CountIn(run, std::format("HORDE incoming marker={} wave=1", marker), from) == 1;

					// Each wave killed as it comes, the last one included.
					size_t killed = 0;
					for (int waited = 0; begun && waited < 120000 && !horde->IsDone(); waited += 100) {
						Run(run, 100);
						for (const uint32_t id : horde->GetMembers()) {
							if (const auto member = game.GetObjectManager().Get(id); member && member->GetHealth() > 0.f) {
								member->Kill();
								++killed;
							}
						}
					}
					Run(run, 300);
					const bool done = horde->IsDone();
					const auto opened = encounters->CountParts(marker);
					const int32_t waves = horde->GetPlan().waves;
					const size_t wavesSpawned = CountIn(run, std::format(" of {} marker={} ", waves, marker), from);
					const size_t defeated = CountIn(run, std::format("HORDE done marker={} ", marker), from);
					const size_t missingCallbacks = CountIn(run, "LEVELEVENT no callback", from) + CountIn(run, "LEVELTRIGGER no native callback", from);
					const auto runMs = utils::get_milliseconds() - started;
					std::cout.rdbuf(consoleBuffer);
					const std::string log = console.str();
					std::cout << log;
					const size_t errors = ConsoleErrors(log) + CountIn(run, "ERROR", from);
					const std::string newGaps = NewGaps(gapsBefore, gap);

					const bool cageClosed = closed.doors == closed.doorsClosed && closed.gatesOn == closed.gates;
					const bool cageOpened = opened.doors == opened.doorsOpened && opened.gatesOn == 0;
					const bool good = begun && cageClosed && spawners == closed.spawners && spawners > 0 && banner && done &&
						wavesSpawned == static_cast<size_t>(waves) && killed > 0 && defeated == 1 && cageOpened && missingCallbacks == 0 && errors == 0 &&
						newGaps.empty();
					Report(verdict, good,
						std::format("markerset={} seed={} started={} doors={} closed={} gates={} on={} spawners={}/{} banner={} waves={}/{} killed={} done={} "
							"opened={} gatesLeft={} missingCallbacks={} errors={} newGaps={} runMs={}",
							chosen, game.GetChainData().GetMarkerSet(), begun, closed.doors, closed.doorsClosed, closed.gates, closed.gatesOn, spawners,
							closed.spawners, banner, wavesSpawned, waves, killed, done, opened.doorsOpened, opened.gatesOn, missingCallbacks, errors,
							newGaps.empty() ? "-" : newGaps, runMs));
				}

				// LEVEL_TUNNELS: each tunnel of the level, entered by the deployed hero, takes it to its far end. The game's
				// TunnelTeleporterModifier walks it in, sends "entered tunnel", teleports it and walks it out along the far
				// end's facing, then sends "exited tunnel". Each tunnel is asked for once (no request again at the far end),
				// and the hero ends within 8 m of the far end (the script walks it 6 m out).
				void CheckLevelTunnelsWork(CampaignGame& run, uint32_t index, const std::string& name) {
					auto& game = *run.game;
					auto* encounters = game.GetEncounters();
					const auto summary = encounters ? encounters->Summarize() : LevelEncounters::Summary {};
					if (summary.tunnelMarkers.empty()) {
						return;
					}
					const std::string verdict = std::format("campaign-level-{:02}-{}-tunnels-work", index, name);
					const auto player = run.Player();
					const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
					if (!hero) {
						Report(verdict, false, std::format("tunnels={} hero=false", summary.tunnelMarkers.size()));
						return;
					}

					std::ostringstream console;
					auto* consoleBuffer = std::cout.rdbuf(console.rdbuf());
					const size_t from = run.trace->size();
					// NotifyPlayer's line: "SERVEREVENT asset=0 object=0 index=0 event=<id> to=player0".
					const auto entered = std::format(" event={} to=", utils::hash_id("PlayerEnteredTunnel"));
					const auto exited = std::format(" event={} to=", utils::hash_id("PlayerExitedTunnel"));

					size_t good = 0;
					std::string details;
					for (const uint32_t marker : summary.tunnelMarkers) {
						const auto tunnel = encounters->GetTunnel(marker);
						const auto* spec = tunnel ? encounters->GetTriggers().Get(tunnel->trigger) : nullptr;
						if (!spec) {
							details += std::format(" {}:no-ends", marker);
							continue;
						}
						const size_t at = run.trace->size();
						hero->SetPosition(spec->area.GetCenter());
						for (int waited = 0; waited < 9000 && CountIn(run, exited, at) == 0; waited += 100) {
							Run(run, 100);
						}
						// The walk out and the script's last 2 s wait: the next tunnel's hero must be free of this one.
						Run(run, 2600);
						const size_t requests = CountIn(run, std::format("TUNNEL marker={} object=", marker), at);
						const bool started = requests > 0 && CountIn(run, std::format("TUNNEL marker={} object={} ", marker, hero->GetId()), at) == requests &&
							CountIn(run, " modifier=0", at) == 0;
						const float left = glm::distance(hero->GetPosition(), tunnel->out);
						const bool through = started && requests == 1 && CountIn(run, entered, at) == 1 && CountIn(run, exited, at) == 1 && left <= 8.f;
						good += through ? 1 : 0;
						details += std::format(" {}:requests={},in={},out={},left={:.1f}m", marker, requests, CountIn(run, entered, at), CountIn(run, exited, at), left);
					}
					std::cout.rdbuf(consoleBuffer);
					const std::string log = console.str();
					std::cout << log;
					const size_t errors = ConsoleErrors(log) + CountIn(run, "ERROR", from);
					Report(verdict, good == summary.tunnelMarkers.size() && errors == 0,
						std::format("tunnels={} through={} errors={} |{}", summary.tunnelMarkers.size(), good, errors, details));
				}

				// The "destroy the machines" objective, end to end, in every level that has breakable structures
				// (LEVEL_BREAKABLES): the game's own objective_DestroyAllDestructables counts each break of a
				// structure with a marker against the number that stood at its Init, sends the percent broken
				// (a shown report at each 25 %), and its ObjectiveStatus gives no medal below half, bronze from
				// half, silver from 70 % and gold from 90 %. The check scores it where the level stands after the
				// structure check, breaks the rest one by one, and scores it again: gold. Runs after the other
				// checks of the level, which need standing structures.
				void CheckLevelMachinesObjective(CampaignGame& run, uint32_t index, const std::string& name) {
					auto& game = *run.game;
					auto* objectives = game.GetLevelObjectives();
					const auto* made = game.GetDestructibles();
					auto& objects = game.GetObjectManager();
					// The breakable structures, and among them those the objective counts (NPC type Destructible, a
					// marker id: Instance::CountObjectiveDestructibles).
					std::vector<ObjectPtr> breakable;
					std::vector<ObjectPtr> structures;
					if (made) {
						for (const auto& entry : made->GetMade()) {
							if (const auto object = objects.Get(entry.objectId); object && object->IsBreakable()) {
								breakable.push_back(object);
								if (object->GetNpcType() == NpcType::Destructible && object->GetMarkerId() != 0) {
									structures.push_back(object);
								}
							}
						}
					}
					if (!objectives || structures.empty()) {
						return;
					}
					const std::string verdict = std::format("campaign-level-{:02}-{}-machines-objective-counts", index, name);
					auto& system = objectives->GetSystem();
					const auto* definition = system.FindByName("DestroyAllDestructables");
					if (!definition) {
						Report(verdict, false, "no script registers DestroyAllDestructables");
						return;
					}
					const uint32_t id = definition->id;
					const auto player = run.Player();
					const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
					const auto standingNow = [&] {
						return static_cast<size_t>(std::ranges::count_if(structures, [](const ObjectPtr& object) {
							return !object->IsMarkedForDeletion() && object->GetHealth() > 0.f;
						}));
					};

					std::ostringstream console;
					auto* consoleBuffer = std::cout.rdbuf(console.rdbuf());
					const size_t from = run.trace->size();

					// Running since the level's start, or started here. Its count at its Init is not kept where the
					// check can read it, so it is worked out: the script sends one update for every break it counts,
					// so the breaks counted so far are its updates so far, and what it counted at its Init is those
					// plus what still stands. (A structure broken earlier may be gone from the level by now.)
					const bool ranBefore = system.IsRunning(id);
					const size_t updatesBefore = CountIn(run, std::format("OBJECTIVE update objective={} ", id), 0);
					size_t starting = updatesBefore + standingNow();
					if (!ranBefore) {
						starting = standingNow();
						game.StartObjectives({ "DestroyAllDestructables" });
					}
					const bool running = system.IsRunning(id);
					if (starting == 0) {
						// Started here with every structure already broken by the checks before: nothing to count.
						std::cout.rdbuf(consoleBuffer);
						std::cout << console.str();
						Report(verdict, running, std::format("running={} startedHere=true structures={} counted=0: none left standing, nothing counted",
							running, structures.size()));
						return;
					}
					const auto medalFor = [starting](size_t destroyed) {
						const double share = starting ? static_cast<double>(destroyed) / static_cast<double>(starting) : 0.0;
						return share >= 0.9 ? ObjectiveStatus::Gold : share >= 0.7 ? ObjectiveStatus::Silver : share >= 0.5 ? ObjectiveStatus::Bronze :
							ObjectiveStatus::Failed;
					};
					const size_t destroyedBefore = ranBefore ? updatesBefore : 0;
					objectives->Score({ 0 });
					const auto medalBefore = system.GetState(id, 0);
					const bool beforeGood = medalBefore == medalFor(destroyedBefore);

					// The rest, one by one as a hero's hit breaks it (an explosion may take neighbours along).
					size_t hits = 0;
					// (Every breakable is broken: one the objective does not count must not move its numbers.)
					for (const auto& object : breakable) {
						if (object->IsMarkedForDeletion() || object->GetHealth() <= 0.f) {
							continue;
						}
						object->SetHealth(0.f);
						game.OnObjectDeath(object, false, false, hero ? hero->GetId() : 0);
						++hits;
						Run(run, 60);
					}
					Run(run, 500);
					const size_t left = standingNow();
					const size_t breaks = CountIn(run, "BREAK object=", from);
					// The script's sends: the percent in data slot 0, and the shown reports.
					const auto updateTag = std::format("OBJECTIVE update objective={} ", id);
					size_t updates = 0;
					size_t shown = 0;
					int32_t lastPercent = -1;
					for (size_t i = from; i < run.trace->size(); ++i) {
						const auto& line = (*run.trace)[i];
						if (!line.starts_with(updateTag)) {
							continue;
						}
						++updates;
						shown += line.find(" show=true ") != std::string::npos || line.find(" show=1 ") != std::string::npos ? 1 : 0;
						if (const auto at = line.find(" data="); at != std::string::npos) {
							lastPercent = std::atoi(line.c_str() + at + 6);
						}
					}
					objectives->Score({ 0 });
					const auto medalAfter = system.GetState(id, 0);
					std::cout.rdbuf(consoleBuffer);
					const std::string log = console.str();
					std::cout << log;
					const size_t errors = ConsoleErrors(log) + CountIn(run, "ERROR", from);

					// What the script sends, replayed (objective_DestroyAllDestructables' HandleEvent): at each death
					// the percent broken, or, once the percent has reached the next 25 % step, that step as a shown
					// report, the step then going up by 25. So few structures leave the last number below 100.
					int32_t expectedLast = -1;
					size_t expectedUpdates = 0;
					size_t expectedShown = 0;
					{
						double step = 25.0;
						for (size_t destroyed = 1; destroyed <= starting; ++destroyed) {
							const double percent = static_cast<double>(destroyed) / static_cast<double>(starting) * 100.0;
							const bool report = percent >= step;
							const double sent = report ? step : percent;
							step += report ? 25.0 : 0.0;
							if (destroyed > destroyedBefore) {
								++expectedUpdates;
								expectedShown += report ? 1 : 0;
								expectedLast = static_cast<int32_t>(sent);
							}
						}
					}
					// Every break still to come was counted and sent as the script sends it, then gold.
					const bool counted = hits == 0 || (breaks >= hits && left == 0 && updates == expectedUpdates && shown == expectedShown && lastPercent == expectedLast);
					const bool good = running && beforeGood && left == 0 && counted && medalAfter == ObjectiveStatus::Gold && errors == 0;
					Report(verdict, good,
						std::format("running={} startedHere={} breakable={} counted={} brokenBefore={} medalBefore={} (expected {}) hits={} breaks={} left={} "
							"updates={}/{} shownReports={}/{} lastPercent={}/{} medalAfter={} errors={}",
							running, !ranBefore, breakable.size(), starting, destroyedBefore, static_cast<int>(medalBefore),
							static_cast<int>(medalFor(destroyedBefore)), hits, breaks, left, updates, expectedUpdates, shown, expectedShown, lastPercent,
							expectedLast, static_cast<int>(medalAfter), errors));
				}

				// Every kind of breakable structure the level makes (LEVEL_BREAKABLES: a DestructibleOrnament with a combatant
				// component and an NPC class), one of each broken as a hero's hit breaks it: BREAK, its AIDefinition's death
				// ability run, no script error, no new gap. A kind an earlier explosion broke counts by its own BREAK. The
				// level's other destructibles (no combatant: Nocturna's roots) are listed.
				void CheckLevelStructuresBreak(CampaignGame& run, uint32_t index, const std::string& name, const std::string& gap) {
					const std::string verdict = std::format("campaign-level-{:02}-{}-structures-break", index, name);
					auto& game = *run.game;
					const auto player = run.Player();
					const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
					const auto* made = game.GetDestructibles();
					auto& objects = game.GetObjectManager();

					std::map<std::string, std::vector<ObjectPtr>> kinds;
					std::map<std::string, size_t> scenery;
					if (made) {
						for (const auto& entry : made->GetMade()) {
							const auto object = objects.Get(entry.objectId);
							if (!object || !object->GetNoun()) {
								continue;
							}
							if (object->IsBreakable()) {
								kinds[object->GetNoun()->GetName()].push_back(object);
							} else {
								++scenery[object->GetNoun()->GetName()];
							}
						}
					}

					std::ostringstream console;
					auto* consoleBuffer = std::cout.rdbuf(console.rdbuf());
					const size_t from = run.trace->size();
					const auto gapsBefore = GapLines(gap);
					const uint32_t noAbility = utils::hash_id("None");

					size_t broken = 0;
					std::string details;
					for (const auto& [noun, members] : kinds) {
						const auto standing = std::ranges::find_if(members, [](const ObjectPtr& object) {
							return !object->IsMarkedForDeletion() && object->GetHealth() > 0.f;
						});
						const bool hit = standing != members.end();
						const ObjectPtr target = hit ? *standing : members.front();
						const size_t at = run.trace->size();
						if (hit) {
							target->SetHealth(0.f);
							game.OnObjectDeath(target, false, false, hero ? hero->GetId() : 0);
							Run(run, 300);
						}
						// Its BREAK line, now, or from an earlier explosion when none of its kind stood any more.
						std::string line;
						for (size_t i = hit ? at : from; i < run.trace->size() && line.empty(); ++i) {
							const auto& traced = (*run.trace)[i];
							if (hit ? traced.starts_with(std::format("BREAK object={} ", target->GetId())) :
								(traced.starts_with("BREAK object=") && traced.find(std::format(" noun={} ", noun)) != std::string::npos)) {
								line = traced;
							}
						}
						const auto& definition = target->GetNoun()->GetAIDefinition();
						const bool wantsAbility = definition && definition->GetDeathAbility() != 0 && definition->GetDeathAbility() != noAbility;
						const bool abilityRan = !line.empty() && (!wantsAbility || line.find("ability=none") == std::string::npos);
						broken += abilityRan ? 1 : 0;
						const auto ability = line.empty() ? std::string("-") : line.substr(line.rfind("ability=") + 8);
						details += std::format(" {}x{}:{}{}", noun.substr(0, noun.find(".Noun")), members.size(), ability,
							abilityRan ? "" : line.empty() ? "(no BREAK)" : "(not run)");
					}
					Run(run, 500);
					std::cout.rdbuf(consoleBuffer);
					const std::string log = console.str();
					std::cout << log;
					const size_t errors = ConsoleErrors(log) + CountIn(run, "ERROR", from);
					const std::string newGaps = NewGaps(gapsBefore, gap);
					std::string sceneryNames;
					for (const auto& [noun, count] : scenery) {
						sceneryNames += std::format(" {}x{}", noun.substr(0, noun.find(".Noun")), count);
					}

					Report(verdict, broken == kinds.size() && errors == 0 && newGaps.empty(),
						std::format("kinds={} broken={} errors={} newGaps={} scenery={} |{}", kinds.size(), broken, errors, newGaps.empty() ? "-" : newGaps,
							sceneryNames.empty() ? " -" : sceneryNames, details));
				}

				// The packet kinds that matter at a level's start, in the order of their first appearance from
				// GameStart on, up to `until` (exclusive) or the end.
				static std::vector<std::string> StartOrder(const std::vector<std::string>& packets, size_t from, size_t until) {
					static const std::set<std::string> kinds { "GameStart", "DebugPing", "DirectorState", "QuickGameMsgs", "ObjectivesInitForLevel",
						"ObjectCreate", "PlayerCharacterDeploy", "LabsPlayerUpdate" };
					std::vector<std::string> order;
					for (size_t i = from; i < std::min(until, packets.size()); ++i) {
						if (kinds.contains(packets[i]) && std::find(order.begin(), order.end(), packets[i]) == order.end()) {
							order.push_back(packets[i]);
						}
					}
					return order;
				}

				static size_t Find(const std::vector<std::string>& packets, std::string_view kind, size_t from) {
					for (size_t i = from; i < packets.size(); ++i) {
						if (packets[i] == kind) {
							return i;
						}
					}
					return packets.size();
				}

				static std::string Join(const std::vector<std::string>& names) {
					std::string joined;
					for (const auto& name : names) {
						joined += (joined.empty() ? "" : ",") + name;
					}
					return joined;
				}

				static uint32_t HighestObjectId(Instance& game) {
					uint32_t highest = 0;
					for (const auto& object : game.GetObjectManager().GetActiveObjects()) {
						highest = std::max(highest, object->GetId());
					}
					return highest;
				}

				static std::set<uint32_t> ObjectIds(Instance& game) {
					std::set<uint32_t> ids;
					for (const auto& object : game.GetObjectManager().GetActiveObjects()) {
						ids.insert(object->GetId());
					}
					return ids;
				}

				// A level started from the pre-run vote, played a little, and won: the vote after it asked for.
				struct WonLevel {
					std::vector<uint8_t> vote;
					std::set<uint32_t> ids;
					uint32_t highestId = 0;
					uint64_t luaGeneration = 0;
					size_t traceAt = 0;
					std::vector<std::string> startOrder;
					uint64_t endMs = 0;
				};

				WonLevel PlayAndWin(CampaignGame& run, bool firstLevel, bool returnToShip = false) {
					WonLevel won;
					auto& game = *run.game;
					if (firstLevel) {
						Deploy(run);
						const size_t before = run.packets->size();
						Arrive(run);
						Run(run, 400);
						won.startOrder = StartOrder(*run.packets, Find(*run.packets, "GameStart", before), run.packets->size());
					}
					won.ids = ObjectIds(game);
					won.highestId = HighestObjectId(game);
					won.luaGeneration = game.GetLua().GetEvents().Generation();
					if (returnToShip) {
						const auto started = utils::get_milliseconds();
						game.OnBossDead();
						std::vector<uint8_t> bytes(8, 0);
						const uint32_t status = 0x20;
						const float value = 1.f;
						std::memcpy(bytes.data(), &status, 4);
						std::memcpy(bytes.data() + 4, &value, 4);
						game.GetServer().HandleOfflinePacket(RakNet::PacketID::PlayerStatusUpdate, bytes);
						for (int waited = 0; waited < 5000 && !game.GetLevelEnd().IsOver(); waited += 20) {
							Run(run, 20);
						}
						won.endMs = utils::get_milliseconds() - started;
					} else {
						WinLevel(run);
						Run(run, 100);
					}
					won.vote = AskForVote(run);
					won.traceAt = run.trace->size();
					return won;
				}

				// Continue from the vote, the client's loading and its DebugPing answer; checks the leak contract
				// (docs/campaign.md) against the level just won.
				// The level's own objects after a start: the teleporters, the obelisks and the exit agents
				// made, against what the level's data and its chosen markersets give. The expectation is
				// worked out here from the data, not from the Instance's once-per-level flags, so a flag left
				// over from the last level (nothing made) fails it.
				struct LevelObjectCensus {
					size_t teleporters = 0;
					size_t teleportersExpected = 0;
					size_t obelisks = 0;
					size_t obelisksExpected = 0;
					size_t exits = 0;
					size_t exitsExpected = 0;
					// LEVEL_DESTRUCTIBLES: every DestructibleOrnament marker of the chosen markersets, 0 with it off.
					size_t destructibles = 0;
					size_t destructiblesExpected = 0;

					bool Matches() const {
						return teleporters == teleportersExpected && obelisks == obelisksExpected && exits == exitsExpected &&
							destructibles == destructiblesExpected;
					}
					std::string Text() const {
						return std::format("teleporters={}/{} obelisks={}/{} exits={}/{} destructibles={}/{}", teleporters, teleportersExpected, obelisks,
							obelisksExpected, exits, exitsExpected, destructibles, destructiblesExpected);
					}
				};

				static LevelObjectCensus CountLevelObjects(Instance& game, uint32_t afterId) {
					LevelObjectCensus census;
					const auto& level = game.GetLevelForCheck();
					const std::string name(game.GetChainData().GetName());

					// Teleporters: a design marker with teleporter data, a noun that runs the teleporter
					// passive and a destination among the design markers (instance.cpp's rule).
					std::vector<MarkerPtr> design;
					for (const char* set : { "_design", "_design_spawners" }) {
						Markerset markerset;
						if (level.GetMarkerset(name + set + ".Markerset", markerset)) {
							for (const auto& marker : markerset.GetMarkers()) {
								design.push_back(marker);
							}
						}
					}
					const auto isDesign = [&design](uint32_t id) {
						return std::any_of(design.begin(), design.end(), [id](const MarkerPtr& marker) { return marker->GetId() == id; });
					};
					std::set<uint32_t> teleporterNouns;
					for (const auto& marker : design) {
						if (const auto& data = marker->GetTeleporterData(); data && isDesign(data->GetDestinationId())) {
							const auto noun = NounDatabase::Instance().Get(marker->GetNoun());
							if (noun && PassiveModifiers::NamedBy(*noun) != 0) {
								++census.teleportersExpected;
								teleporterNouns.insert(marker->GetNoun());
							}
						}
					}
					census.exitsExpected = Config::GetBool(ConfigKey::CONFIG_LEVEL_END) ?
						std::count_if(design.begin(), design.end(), [](const MarkerPtr& marker) { return marker->GetNoun() == LevelExit::NounId(); }) : 0;

					// Obelisks: the two obelisk nouns in the markersets chosen for this level.
					const uint32_t health = utils::hash_id("prefab_health_obelisk.Noun");
					const uint32_t boss = utils::hash_id("prefab_boss_obelisk.Noun");
					const bool destructiblesOn = Config::GetBool(ConfigKey::CONFIG_LEVEL_DESTRUCTIBLES);
					for (const auto& set : game.ChooseMarkersets()) {
						Markerset markerset;
						if (level.GetMarkerset(set, markerset)) {
							census.obelisksExpected += markerset.GetMarkersByType(health).size() + markerset.GetMarkersByType(boss).size();
						}
					}
					// The destructibles: of the markersets the client loads.
					for (const auto& set : game.ClientDrawnMarkersets()) {
						Markerset markerset;
						if (level.GetMarkerset(set, markerset)) {
							for (const auto& marker : markerset.GetMarkers()) {
								const auto noun = NounDatabase::Instance().Get(marker->GetNoun());
								census.destructiblesExpected += destructiblesOn && noun && noun->GetType() == NounType::DestructibleOrnament ? 1 : 0;
							}
						}
					}

					for (const auto& object : game.GetObjectManager().GetActiveObjects()) {
						if (object->GetId() <= afterId) {
							continue;
						}
						const auto noun = object->GetNounId();
						census.teleporters += teleporterNouns.contains(noun) ? 1 : 0;
						census.obelisks += noun == health || noun == boss ? 1 : 0;
						census.destructibles += object->IsLevelScenery() ? 1 : 0;
					}
					if (auto* exit = game.GetLevelExit()) {
						for (const auto& agent : exit->GetAgents()) {
							census.exits += agent && agent->GetId() > afterId ? 1 : 0;
						}
					}
					return census;
				}

				struct MoveResult {
					bool good = false;
					std::string details;
					std::vector<std::string> startOrder;
					LevelObjectCensus census;
				};

				// GamePrepareForStart's seed for a level: one of its "<level>_ai_<n>.Markerset" seeds (the first, or with
				// HORDE_EVERY_LEVEL the first that draws a horde: 1-2's second, 1-3's seventh; tests/markersetroll_test.cpp
				// pins which against the client's assets).
				static bool IsLevelVariantSeed(const std::string& level, uint32_t seed) {
					const uint32_t attempts = Config::GetBool(ConfigKey::CONFIG_HORDE_EVERY_LEVEL) ? 64 : 1;
					for (uint32_t attempt = 1; attempt <= attempts; ++attempt) {
						if (LevelVariantSeed(level, attempt) == seed) {
							return true;
						}
					}
					return false;
				}

				MoveResult ContinueAndCheck(CampaignGame& run, const WonLevel& won, uint32_t expectIndex, const std::string& expectName) {
					MoveResult result;
					auto& game = *run.game;
					const auto player = run.Player();
					const size_t continueAt = run.packets->size();
					const uint32_t leaderVoted = At<uint32_t>(won.vote, 0x29);
					// What a client can hold at the vote, so the move must clear it (Server::EndLevel): a basic
					// and a squad request waiting, a busy window and an answered request sync.
					constexpr uint8_t heldSync = 7;
					if (const auto client = game.GetServer().GetClient(uint8_t { 0 })) {
						client->SetPendingBasicAttack(RakNet::PendingBasicAttack { .expiresAt = game.GetTime() + 60000 });
						client->SetPendingBasicAttack(RakNet::PendingBasicAttack { .expiresAt = game.GetTime() + 60000 }, true);
						client->SetBusyWindow(HeroAction::BusyWindow { .objectId = 1, .sync = heldSync, .end = game.GetTime() + 60000 });
						client->GetRequestSyncs().Record(heldSync, RequestSyncs::Answer::Accepted, game.GetTime());
					}
					Deploy(run, false);
					const auto prepareBytes = LastBytes(run, RakNet::PacketID::GamePrepareForStart);
					const size_t beforeArrive = run.packets->size();
					Arrive(run);
					const auto clockAtPing = game.GetObjectiveTimeMs();
					Run(run, 400);

					const auto& packets = *run.packets;
					const size_t gameStartAt = Find(packets, "GameStart", beforeArrive);
					const bool prepareFirst = continueAt < packets.size() && packets[continueAt] == "GamePrepareForStart";
					size_t earlyWorld = 0;
					for (size_t i = continueAt; i < std::min(gameStartAt, packets.size()); ++i) {
						earlyWorld += packets[i] == "ObjectCreate" || packets[i] == "ObjectDelete" || packets[i] == "ObjectivesInitForLevel" ? 1 : 0;
					}
					const auto& chain = ChainLevels::Game();
					const std::string expectLevel = expectName + ".Level";
					const bool prepareFields = prepareBytes.size() >= 16 && At<uint32_t>(prepareBytes, 0) == utils::hash_id(expectLevel) &&
						IsLevelVariantSeed(expectName, At<uint32_t>(prepareBytes, 4)) && At<uint32_t>(prepareBytes, 4) == game.GetChainData().GetMarkerSet() &&
						At<uint32_t>(prepareBytes, 8) == 1 &&
						At<uint32_t>(prepareBytes, 12) == expectIndex;
					result.startOrder = StartOrder(packets, gameStartAt, packets.size());

					// Objects: none of level 1's, and level 2's own.
					size_t oldObjects = 0;
					for (const auto& object : game.GetObjectManager().GetActiveObjects()) {
						oldObjects += object->GetId() <= won.highestId ? 1 : 0;
					}
					const size_t newObjects = game.GetObjectManager().GetActiveObjects().size();
					size_t oldModifiers = 0;
					for (const auto id : won.ids) {
						oldModifiers += game.GetModifiers().GetManager().GetAll(id).size();
					}
					// The trace after the move names no level-1 object, and has level 2's own lines.
					size_t oldTraced = 0;
					size_t newSpawns = 0;
					for (size_t i = won.traceAt; i < run.trace->size(); ++i) {
						const auto& line = (*run.trace)[i];
						if (line.starts_with("SPAWN object=")) {
							const auto id = static_cast<uint32_t>(std::strtoul(line.c_str() + 13, nullptr, 10));
							newSpawns += id > won.highestId ? 1 : 0;
						}
						for (const char* key : { "object=", "agent=", "caster=", "target=" }) {
							for (size_t at = line.find(key); at != std::string::npos; at = line.find(key, at + 1)) {
								char* end = nullptr;
								const auto id = static_cast<uint32_t>(std::strtoul(line.c_str() + at + std::strlen(key), &end, 10));
								// "target=162.04,-734.99,0.14" is a position, not an object.
								const bool position = end && (*end == '.' || *end == ',');
								oldTraced += id != 0 && !position && won.ids.contains(id) ? 1 : 0;
							}
						}
					}
					const bool newLua = game.GetLua().GetEvents().Generation() != won.luaGeneration && game.GetLua().GetEvents().Size() == 0;

					auto* encounters = game.GetEncounters();
					const auto summary = encounters ? encounters->Summarize() : LevelEncounters::Summary {};
					const auto& state = game.GetDirectorState();
					const bool directorZero = !state.bossComplete && !state.hordeSpawned && state.bossId == 0 && !state.captainSpawned;
					const auto& spawner = game.GetDirectorSpawnerForCheck();
					const bool directorBuilt = spawner.GetWanderPointCount() + spawner.GetSpikeSetCount() > 0;
					const bool bossFound = summary.bosses == 1 && !summary.bossStarted && game.GetPreparedLeader() == leaderVoted && leaderVoted != 0;
					const auto records = game.GetObjectiveRecords();
					const bool levelOn = !game.GetLevelEnd().IsOver() && !game.GetBoss().IsBossDead();
					const auto& vote = game.GetChainData();
					const bool chainState = vote.GetLevelIndex() == expectIndex && vote.GetName() == expectName && !vote.IsCompleted() &&
						vote.GetNextIndex() == 0 && vote.GetProgression() == won.vote[0x10];
					const bool catalyst = player && static_cast<bool>(player->GetCatalyst(0)) &&
						Count(run, "LEVEL catalysts resent", won.traceAt) == 1;
					const auto client = game.GetServer().GetClient(uint8_t { 0 });
					const bool clientClean = client && !client->GetPendingBasicAttack() && !client->GetPendingBasicAttack(true) && !client->GetBusyWindow() &&
						!client->GetRequestSyncs().Was(heldSync, RequestSyncs::Answer::Accepted, game.GetTime()) &&
						client->GetGameState() == GameState::Dungeon;
					const bool heroes = player && player->GetDeployedCharacterObject() && player->GetDeployedCharacterObject()->GetId() > won.highestId;
					const bool moved = Count(run, "LEVEL next from=", won.traceAt) == 1;
					result.census = CountLevelObjects(game, won.highestId);

					result.good = result.census.Matches() && moved && prepareFirst && prepareFields && earlyWorld == 0 && oldObjects == 0 && newObjects > 0 && oldModifiers == 0 &&
						oldTraced == 0 && newSpawns > 0 && newLua && directorZero && directorBuilt && bossFound && !records.empty() && clockAtPing < 2000 &&
						levelOn && chainState && catalyst && clientClean && heroes && chain.LevelName(expectIndex) == expectName;
					result.details = std::format("moved={} prepareFirst={} prepareFields={} worldBeforeGameStart={} oldObjects={} newObjects={} oldModifiers={} "
						"oldIdsTraced={} newSpawns={} newLua={} directorZero={} directorBuilt={} bossFound={} leader={} objectives={} clockAtPingMs={} "
						"levelOn={} chain={}:{}:completed={}:won={} catalystKept={} clientClean={} newHeroes={} {}",
						moved, prepareFirst, prepareFields, earlyWorld, oldObjects, newObjects, oldModifiers, oldTraced, newSpawns, newLua, directorZero,
						directorBuilt, bossFound, NounName(game.GetPreparedLeader()), records.size(), clockAtPing, levelOn, vote.GetLevelIndex(),
						vote.GetName(), vote.IsCompleted(), vote.GetProgression(), catalyst, clientClean, heroes, result.census.Text());
					return result;
				}

				static Instance::CampaignKeys ContinueOn() {
					Instance::CampaignKeys keys;
					keys.chainContinue = true;
					return keys;
				}

				// 1-1 played and won, Continue: 1-2 starts in the same game as a first level does, and nothing of
				// 1-1 is left; then 1-2 won and Continue again to 1-3. The catalyst held at 1-1's end stays.
				void CheckContinueLoadsTheNextLevelClean() {
					auto run = StartLevel(1, ContinueOn(), "campaign-chain", false);
					auto& game = *run->game;
					auto won = PlayAndWin(*run, true);
					// Only after the first level's start, so its catalysts are not resent there.
					if (const auto player = run->Player()) {
						player->SetCatalyst(Catalyst(CatalystType::Damage, CatalystRarity::Common, false), 0);
					}
					const bool voteNext = At<uint32_t>(won.vote, 0x04) == 2 && At<uint32_t>(won.vote, 0x49) == 5;
					auto move = ContinueAndCheck(*run, won, 2, "zelems_3");
					// 1-2 has its boss-arena teleporter and obelisks in the data; none made would block its boss.
					const bool hasLevelObjects = move.census.teleportersExpected > 0 && move.census.obelisksExpected > 0;
					Report("campaign-continue-loads-1-2-clean", voteNext && move.good && hasLevelObjects,
						std::format("voteNamesNext={} levelObjectsInData={} {}", voteNext, hasLevelObjects, move.details));

					const bool sameOrder = !won.startOrder.empty() && won.startOrder == move.startOrder;
					Report("campaign-continue-packets-in-client-order", sameOrder && move.details.find("prepareFirst=true") != std::string::npos &&
						move.details.find("worldBeforeGameStart=0") != std::string::npos,
						std::format("first=[{}] next=[{}]", Join(won.startOrder), Join(move.startOrder)));

					auto second = PlayAndWin(*run, false);
					const bool voteThird = At<uint32_t>(second.vote, 0x04) == 3 && At<uint32_t>(second.vote, 0x00) == utils::hash_id("nocturna_4.Level") &&
						At<uint8_t>(second.vote, 0x10) == 2 && At<uint32_t>(second.vote, 0x49) == 5;
					auto third = ContinueAndCheck(*run, second, 3, "nocturna_4");
					Report("campaign-second-continue-1-2-to-1-3", voteThird && third.good && game.GetLevelCount() == 3,
						std::format("voteNamesThird={} levels={} {}", voteThird, game.GetLevelCount(), third.details));
				}

				// Of 1-1..1-4 only 1-1 and 1-4 have a LevelExitPoint (docs/campaign.md), so 1-1 -> 1-2 cannot show
				// the exit made again. 1-3 (none) won, Continue to 1-4: its exit agent must be made.
				void CheckContinueRebuildsTheExit() {
					auto run = StartLevel(3, ContinueOn(), "campaign-exit", false);
					auto won = PlayAndWin(*run, true);
					// ContinueAndCheck wants a catalyst kept across the move.
					if (const auto player = run->Player()) {
						player->SetCatalyst(Catalyst(CatalystType::Damage, CatalystRarity::Common, false), 0);
					}
					auto move = ContinueAndCheck(*run, won, 4, "nocturna_1");
					const bool exitInData = move.census.exitsExpected > 0;
					Report("campaign-continue-1-3-to-1-4-makes-its-exit", move.good && exitInData,
						std::format("exitInData={} {}", exitInData, move.details));
				}

				// A Continue the server will not take cashes out: with CHAIN_CONTINUE off (the bytes forced Cash Out
				// already), and at 6-4 -> 7-1 without CHAIN_ACROSS_TIERS (the Warp Drive rule). The level stays.
				void CheckRefusedContinueCashesOut() {
					std::string details;
					bool good = true;
					for (const auto& [index, continueOn] : { std::pair<uint32_t, bool> { 1, false }, std::pair<uint32_t, bool> { 24, true } }) {
						Instance::CampaignKeys keys;
						keys.chainContinue = continueOn;
						auto run = StartLevel(index, keys, std::format("campaign-refused-{}", index), false);
						auto won = PlayAndWin(*run, true);
						const size_t before = run->packets->size();
						Deploy(*run, false);
						const auto cashOut = LastBytes(*run, RakNet::PacketID::ChainVoteMsgs, 2);
						const bool sentCashOut = !cashOut.empty() && run->packets->size() > before;
						const auto client = run->game->GetServer().GetClient(uint8_t { 0 });
						const bool inCashOut = client && client->GetGameState() == GameState::ChainCashOut;
						const bool stayed = run->game->GetChainData().GetLevelIndex() == index && run->game->GetLevelCount() == 1;
						const bool noPrepare = Find(*run->packets, "GamePrepareForStart", before) == run->packets->size();
						const auto cap = At<uint32_t>(won.vote, 0x49);
						const bool one = sentCashOut && inCashOut && stayed && noPrepare && ClientForcesCashOut(cap, At<uint8_t>(won.vote, 0x10));
						good = good && one;
						details += std::format(" index{}:continue={}:cap={}:cashOutSent={}:inCashOut={}:stayed={}:noPrepare={}", index, continueOn, cap,
							sentCashOut, inCashOut, stayed, noPrepare);
					}
					Report("campaign-refused-continue-cashes-out", good, details);
				}

				// With CHAIN_CONTINUE on, Cash Out after 1-1 is today's: 0xA9 2, the cash-out state, 0xAB on its ask.
				void CheckCashOutWithContinueOn() {
					auto run = StartLevel(1, ContinueOn(), "campaign-cashout", false);
					auto won = PlayAndWin(*run, true);
					auto& server = run->game->GetServer();
					server.HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
					const bool toCashOut = !LastBytes(*run, RakNet::PacketID::ChainVoteMsgs, 2).empty();
					server.HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 4 });
					const auto cashOut = LastBytes(*run, RakNet::PacketID::ChainCashOutMsgs);
					const auto client = server.GetClient(uint8_t { 0 });
					const bool inCashOut = client && client->GetGameState() == GameState::ChainCashOut;
					const bool allowedBefore = !ClientForcesCashOut(At<uint32_t>(won.vote, 0x49), At<uint8_t>(won.vote, 0x10));
					Report("campaign-cash-out-after-1-1-with-continue-on", toCashOut && inCashOut && cashOut.size() == 1 + 712 && allowedBefore &&
						run->game->GetLevelCount() == 1,
						std::format("subtype2={} inCashOut={} cashOutBytes={} continueWasAllowed={}", toCashOut, inCashOut, cashOut.size(), allowedBefore));
				}

				// With AI_MOBS on (its own process, PHYLUM_CHECK_SUITE=campaign: the key is read once): mobs by the
				// hero think before the move and after it, and the move leaves nothing of level 1.
				void CheckContinueWithAiMobs() {
					if (!Config::GetBool(ConfigKey::CONFIG_AI_MOBS)) {
						mReport << "MODIFIER campaign-continue-with-ai-mobs skipped AI_MOBS is off in this folder (run with AI_MOBS=true, PHYLUM_CHECK_SUITE=campaign)\n";
						return;
					}
					auto run = StartLevel(1, ContinueOn(), "campaign-ai", false);
					auto& game = *run->game;
					const auto spawnMobs = [&run, &game] {
						const auto player = run->Player();
						const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
						size_t made = 0;
						for (int i = 0; hero && i < 3; ++i) {
							if (const auto mob = game.SpawnCreature(utils::hash_id("ZelemBasicHybrid.Noun"), hero->GetPosition() + glm::vec3(6.f + 2.f * i, 0.f, 0.f),
								glm::quat(1.f, 0.f, 0.f, 0.f))) {
								++made;
							}
						}
						return made;
					};
					Deploy(*run);
					Arrive(*run);
					Run(*run, 200);
					const auto ticks0 = AI::BrainTicksForCheck();
					const auto madeBefore = spawnMobs();
					Run(*run, 2000);
					const auto ticks1 = AI::BrainTicksForCheck();
					if (const auto player = run->Player()) {
						player->SetCatalyst(Catalyst(CatalystType::Damage, CatalystRarity::Common, false), 0);
					}
					auto won = PlayAndWin(*run, false);
					auto move = ContinueAndCheck(*run, won, 2, "zelems_3");
					const auto ticks2 = AI::BrainTicksForCheck();
					const auto madeAfter = spawnMobs();
					Run(*run, 2000);
					const auto ticks3 = AI::BrainTicksForCheck();
					Report("campaign-continue-with-ai-mobs", madeBefore > 0 && ticks1 > ticks0 && move.good && madeAfter > 0 && ticks3 > ticks2,
						std::format("mobsBefore={} brainTicksBefore={} mobsAfter={} brainTicksAfter={} {}", madeBefore, ticks1 - ticks0, madeAfter, ticks3 - ticks2,
							move.details));
				}

				static size_t CountBytes(const CampaignGame& run, RakNet::PacketID id, uint8_t subtype, size_t from = 0) {
					size_t count = 0;
					for (size_t i = from; i < run.bytes->size(); ++i) {
						const auto& [packet, data] = (*run.bytes)[i];
						count += packet == static_cast<uint8_t>(id) && !data.empty() && data[0] == subtype ? 1 : 0;
					}
					return count;
				}

				// Between levels the countdown's end cashes out (CHAIN_VOTE_TIMEOUT): 1 s here, on this instance.
				void CheckVoteTimeoutCashesOut() {
					auto keys = ContinueOn();
					keys.voteSeconds = 1;
					auto run = StartLevel(1, keys, "campaign-timeout", false);
					auto won = PlayAndWin(*run, true);
					auto& server = run->game->GetServer();
					const size_t from = run->bytes->size();
					Run(*run, 500);
					server.UpdateVotes(run->game->GetTime());
					const bool waited = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 2, from) == 0;
					Run(*run, 900);
					server.UpdateVotes(run->game->GetTime());
					const auto client = server.GetClient(uint8_t { 0 });
					const bool cashedOut = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 2, from) == 1 && client &&
						client->GetGameState() == GameState::ChainCashOut && Count(*run, "VOTE timeout client=0 action=cashout") == 1;
					Run(*run, 300);
					server.UpdateVotes(run->game->GetTime());
					const bool once = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 2, from) == 1;
					// A Continue clicked as the countdown cashed out: ignored, no level start, still cashing out.
					const size_t lateFrom = run->packets->size();
					const size_t lateTrace = run->trace->size();
					const uint32_t squad = run->user->GetSquads().empty() ? 0 : run->user->GetSquads().front()->GetId();
					server.HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 1, 1, static_cast<uint8_t>(squad), static_cast<uint8_t>(squad >> 8),
						static_cast<uint8_t>(squad >> 16), static_cast<uint8_t>(squad >> 24) });
					const bool lateIgnored = Count(*run, "LEVEL deploy ignored client=0", lateTrace) == 1 && Count(*run, "LEVEL next from=") == 0 &&
						std::count(run->packets->begin() + static_cast<std::ptrdiff_t>(lateFrom), run->packets->end(), "GamePrepareForStart") == 0 &&
						client && client->GetGameState() == GameState::ChainCashOut;
					Report("campaign-vote-timeout-cashes-out", won.vote.size() == 0x151 && waited && cashedOut && once && lateIgnored,
						std::format("waitedBeforeEnd={} cashedOut={} once={} lateContinueIgnored={}", waited, cashedOut, once, lateIgnored));
				
					// The countdown's Cash Out hands the chain's rewards over as the click does, and the web API's
					// commit (as exitGame runs it) credits them once to the check account under ./storage/check.
					const auto committed = CommitTheHandOver(*run, 1);
					Report("campaign-vote-timeout-hands-over-the-rewards", cashedOut && committed.good, committed.details);
				}

				struct Committed {
					bool good = false;
					std::string details;
				};

				// After a Cash Out: exactly one LOOT hand-over in the trace, one grant waiting, and User::CommitRewards
				// (save on, as exitGame does it in a check: the file goes under ./storage/check) applies it once,
				// adding the DNA the votes showed (voteDna), the chain's XP and the staged parts.
				Committed CommitTheHandOver(CampaignGame& run, size_t levels, int64_t voteDna = -1, int64_t dnaBefore = 0, uint32_t xpGain = 0,
					size_t parts = 0, uint32_t levelBefore = 1, uint32_t xpBefore = 0) {
					Committed result;
					auto& user = *run.user;
					const bool lootOn = Config::GetBool(ConfigKey::CONFIG_LOOT_REWARDS) && Config::GetBool(ConfigKey::CONFIG_SAVE_REWARDS);
					const size_t handOvers = Count(run, "LOOT hand-over player=0 dna=");
					const size_t pending = user.get_rewards().Pending();
					const auto partsBefore = user.get_parts().size();
					// The account file exists before its first reward, as a player's does.
					const bool saved = user.Save();
					const auto applied = user.CommitRewards(true, "check");
					const auto again = user.CommitRewards(true, "check");
					const auto& account = user.get_account();
					bool amounts = true;
					if (voteDna >= 0) {
						const auto expected = XpAward::Apply(levelBefore, xpBefore, xpGain);
						amounts = static_cast<int64_t>(account.dna) == dnaBefore + voteDna && account.level == expected.level &&
							account.xp == expected.xp && user.get_parts().size() == partsBefore + parts && parts == levels;
					}
					std::error_code error;
					const auto file = std::filesystem::path(user.FilePath());
					const bool inCheckFolder = file.parent_path().filename() == "check" && std::filesystem::exists(file, error);
					result.good = lootOn && handOvers == 1 && pending == 1 && saved && applied == 1 && again == 0 && amounts && inCheckFolder;
					result.details = std::format("handOvers={} pending={} applied={} again={} dna={} level={} xp={} parts={}->{} amounts={} file={}",
						handOvers, pending, applied, again, account.dna, account.level, account.xp, partsBefore, user.get_parts().size(), amounts,
						inCheckFolder ? "storage/check" : file.string());
					return result;
				}

				// Win 1-1, Continue, win 1-2, Cash Out: the one hand-over holds both levels (docs/loot.md): the
				// ledger counted 2 levels, the cash-out block 2 planets and 2 items, the account gets the DNA both
				// votes showed, the chain's XP (one award per level) and the 2 parts, once. The DNA is put in the
				// ledger as a kill credits it, 7 in 1-1 and 11 in 1-2, so each vote has its own.
				void CheckChainCashOutCreditsBothLevels() {
					auto run = StartLevel(1, ContinueOn(), "campaign-chain-cashout", false);
					auto& game = *run->game;
					auto& ledger = game.GetRewardLedger();
					Deploy(*run);
					Arrive(*run);
					Run(*run, 200);
					ledger.AddDna(0, 7);
					auto first = PlayAndWin(*run, false);
					if (const auto player = run->Player()) {
						player->SetCatalyst(Catalyst(CatalystType::Damage, CatalystRarity::Common, false), 0);
					}
					auto move = ContinueAndCheck(*run, first, 2, "zelems_3");
					ledger.AddDna(0, 11);
					auto second = PlayAndWin(*run, false);

					const auto levels = ledger.LevelsCompleted(0);
					const auto& block = game.GetCashOutData();
					const auto planets = block.planetsCompleted;
					const auto staged = ledger.CashOutItems(0).size();
					const auto pickups = ledger.Pickups(0).size();
					const auto xpGain = ledger.XpGain(0);
					const auto voteDna1 = At<uint32_t>(first.vote, 0x55);
					const auto voteDna2 = At<uint32_t>(second.vote, 0x55);
					const bool blockGood = levels == 2 && planets == 2 && staged == 2 && block.dna[0] == 18 && game.GetCashOutFallback().empty();
					const auto& account = run->user->get_account();
					const int64_t dnaBefore = account.dna;
					const uint32_t levelBefore = account.level;
					const uint32_t xpBefore = account.xp;

					game.GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
					const auto client = game.GetServer().GetClient(uint8_t { 0 });
					const bool inCashOut = client && client->GetGameState() == GameState::ChainCashOut;
					const auto committed = CommitTheHandOver(*run, 2, static_cast<int64_t>(voteDna1) + voteDna2, dnaBefore, xpGain, staged + pickups,
						levelBefore, xpBefore);
					Report("campaign-chain-cash-out-credits-both-levels",
						move.good && voteDna1 == 7 && voteDna2 == 11 && xpGain > 0 && blockGood && inCashOut && committed.good,
						std::format("moved={} voteDna={}+{} ledgerLevels={} planets={} items={} blockDna={} xpGain={} fallback=[{}] inCashOut={} {}",
							move.good, voteDna1, voteDna2, levels, planets, staged, block.dna[0], xpGain, game.GetCashOutFallback(), inCashOut,
							committed.details));

					// SAVE_PROGRESSION: the same one grant carries the chain's highest won index, 2, into the saved file.
					const bool line = HandOverCarries(*run, 2);
					const auto file = FileProgression(*run->user);
					Report("campaign-chain-cash-out-records-progression-2",
						move.good && committed.good && line && account.chainProgression == 2 && file == 2,
						std::format("moved={} committed={} handOverLine={} account={} file={}", move.good, committed.good, line,
							account.chainProgression, file));
				}

				// The account file a check user's commit saved (./storage/check), read back: its chain_progression,
				// -1 when there is no file.
				static int64_t FileProgression(const SporeNet::User& user) {
					pugi::xml_document document;
					if (!document.load_file(user.FilePath().c_str())) {
						return -1;
					}
					return document.child("user").child("account").child("chain_progression").text().as_llong(-1);
				}

				// The run's one "LOOT hand-over player=0 dna=..." line ends with this chain_progression.
				bool HandOverCarries(const CampaignGame& run, uint32_t progression) const {
					const auto end = std::format(" chain_progression={}", progression);
					size_t lines = 0;
					bool carries = false;
					for (const auto& line : *run.trace) {
						if (line.starts_with("LOOT hand-over player=0 dna=")) {
							++lines;
							carries = line.ends_with(end);
						}
					}
					return lines == 1 && carries;
				}

				static void RemoveCheckAccount(const std::string& name) {
					std::error_code error;
					const auto file = SporeNet::StorageFile::CheckFolder() / (name + ".xml");
					for (const char* suffix : { "", ".bak", ".pre-loot", ".tmp" }) {
						std::filesystem::remove(file.string() + suffix, error);
					}
				}

				static std::string NodeText(const pugi::xml_node& node) {
					std::ostringstream out;
					node.print(out, "\t", pugi::format_default, pugi::encoding_latin1);
					return out.str();
				}

				// account-copy-save-changes-only-the-reward (only with env DARKSPORE_ACCOUNT_COPY naming a copy of a
				// player's account file, never the file itself): the server's own User::Load and User::Save (every
				// node of the user) on that copy under ./storage/check give its bytes back unchanged, and one
				// committed grant (12 DNA, 3000 XP, one Special part, and with SAVE_PROGRESSION a won 1-1's
				// chain_progression 1) changes only <dna>, <xp>/<level>, <chain_progression> (when it raises it) and
				// adds one <part> at the end; the pre-loot copy holds the bytes from before.
				void CheckAccountCopySave() {
					const char* copy = std::getenv("DARKSPORE_ACCOUNT_COPY");
					if (!copy) {
						mReport << "MODIFIER account-copy-save-changes-only-the-reward skipped DARKSPORE_ACCOUNT_COPY is not set\n";
						return;
					}
					namespace fs = std::filesystem;
					const std::string name = "account-copy";
					const auto file = SporeNet::StorageFile::CheckFolder() / (name + ".xml");
					std::error_code error;
					for (const char* suffix : { "", ".bak", ".pre-loot", ".tmp" }) {
						fs::remove(file.string() + suffix, error);
					}
					fs::copy_file(copy, file, error);
					const auto readAll = [](const fs::path& path) {
						std::ifstream in(path, std::ios::binary);
						return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
					};
					const auto originalBytes = readAll(file);
					// User::Load reads the creatures against the template database, as the server does.
					(void)GetApp().GetSporeNetForCheck();
					auto user = std::make_shared<SporeNet::User>(name);
					const bool inCheck = SporeNet::StorageFile::CheckMode() && user->FilePath() == file.string() && !originalBytes.empty();
					const bool loaded = inCheck && user->Load();
					const bool saved = loaded && user->Save();
					const bool sameBytes = saved && readAll(file) == originalBytes;

					const auto dnaBefore = user->get_account().dna;
					LootItem item;
					item.rigblock = 10302;
					item.suffix = 10218;
					item.itemLevel = 11;
					item.rarity = LootRarity::special;
					SporeNet::RewardGrant grant;
					grant.dna = 12;
					grant.xpGain = 3000;
					grant.parts.push_back(SporeNet::Part::FromLoot(item, 1764374400, 30));
					// SAVE_PROGRESSION: a won 1-1's Cash Out also carries chain_progression 1.
					const bool progressionOn = Config::GetBool(ConfigKey::CONFIG_SAVE_PROGRESSION) &&
						Config::GetBool(ConfigKey::CONFIG_SAVE_REWARDS) && Config::GetBool(ConfigKey::CONFIG_LOOT_REWARDS);
					const auto progressionBefore = user->get_account().chainProgression;
					grant.chainProgression = progressionOn ? 1 : 0;
					user->get_rewards().Post(std::move(grant));
					const auto applied = loaded ? user->CommitRewards(true, "check") : 0;
					const bool preLoot = readAll(file.string() + ".pre-loot") == originalBytes;

					pugi::xml_document before;
					pugi::xml_document after;
					const bool parsed = before.load_string(originalBytes.c_str()) && after.load_file(file.c_str());
					const auto userBefore = before.child("user");
					const auto userAfter = after.child("user");
					std::vector<std::string> namesBefore, namesAfter, otherNodesChanged, accountChanged;
					for (const auto& node : userBefore.children()) namesBefore.emplace_back(node.name());
					for (const auto& node : userAfter.children()) namesAfter.emplace_back(node.name());
					for (const auto& node : userBefore.children()) {
						const std::string node_name = node.name();
						if (node_name != "account" && node_name != "parts" && NodeText(node) != NodeText(userAfter.child(node.name()))) {
							otherNodesChanged.push_back(node_name);
						}
					}
					for (const auto& field : userBefore.child("account").children()) {
						if (NodeText(field) != NodeText(userAfter.child("account").child(field.name()))) {
							accountChanged.emplace_back(field.name());
						}
					}
					bool onlyReward = std::find(accountChanged.begin(), accountChanged.end(), "dna") != accountChanged.end();
					for (const auto& field : accountChanged) {
						onlyReward = onlyReward && (field == "dna" || field == "xp" || field == "level" || field == "chain_progression");
					}
					// chain_progression changes exactly when the grant raises it (an account below 1, key on).
					const bool progressionChanged = std::find(accountChanged.begin(), accountChanged.end(), "chain_progression") != accountChanged.end();
					const auto progressionAfter = userAfter.child("account").child("chain_progression").text().as_uint();
					const bool raises = progressionOn && progressionBefore < 1;
					const bool progressionGood = progressionChanged == raises && progressionAfter == (raises ? 1u : progressionBefore);
					std::vector<std::string> partsBefore, partsAfter;
					for (const auto& part : userBefore.child("parts").children()) partsBefore.push_back(NodeText(part));
					for (const auto& part : userAfter.child("parts").children()) partsAfter.push_back(NodeText(part));
					const bool partsGood = partsAfter.size() == partsBefore.size() + 1 && std::equal(partsBefore.begin(), partsBefore.end(), partsAfter.begin());
					const bool dnaGood = userAfter.child("account").child("dna").text().as_ullong() == static_cast<uint64_t>(dnaBefore) + 12;
					Report("account-copy-save-changes-only-the-reward",
						inCheck && loaded && saved && sameBytes && applied == 1 && preLoot && parsed && namesBefore == namesAfter && otherNodesChanged.empty() &&
							onlyReward && partsGood && dnaGood && progressionGood,
						std::format("loaded={} plainSaveSameBytes={} bytes={} applied={} preLoot={} nodes={}/{} otherNodesChanged=[{}] accountChanged=[{}] "
							"parts={}->{} dna={}->{} chain_progression={}->{} saveProgression={}", loaded, sameBytes, originalBytes.size(), applied, preLoot,
							namesBefore.size(), namesAfter.size(), Join(otherNodesChanged), Join(accountChanged), partsBefore.size(), partsAfter.size(),
							dnaBefore, userAfter.child("account").child("dna").text().as_string(), progressionBefore, progressionAfter, progressionOn));
					for (const char* suffix : { "", ".bak", ".pre-loot", ".tmp" }) {
						fs::remove(file.string() + suffix, error);
					}
				}

				// A Cash Out [02] the client sends anywhere but the vote after a won level (here: in the Dungeon,
				// mid-level) still goes to the cash-out screen, as base4 did, but hands nothing over: the chain's
				// one hand-over is kept for the real Cash Out.
				void CheckStrayCashOutKeepsTheRewards() {
					auto run = StartLevel(1, ContinueOn(), "campaign-stray-cashout", false);
					auto& game = *run->game;
					Deploy(*run);
					Arrive(*run);
					Run(*run, 200);
					auto& ledger = game.GetRewardLedger();
					ledger.AddDna(0, 5);
					const size_t traceAt = run->trace->size();
					game.GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
					const auto client = game.GetServer().GetClient(uint8_t { 0 });
					const bool screen = client && client->GetGameState() == GameState::ChainCashOut &&
						!LastBytes(*run, RakNet::PacketID::ChainVoteMsgs, 2).empty();
					const bool skipped = Count(*run, "LOOT hand-over client=0 skipped=not at the vote after a win", traceAt) == 1 &&
						Count(*run, "LOOT hand-over player=0 dna=", traceAt) == 0;
					const bool kept = !ledger.HandedOver(0) && ledger.Dna(0) == 5 && run->user->get_rewards().Pending() == 0;
					Report("campaign-stray-cash-out-keeps-the-rewards", screen && skipped && kept,
						std::format("cashOutScreen={} handOverSkipped={} ledgerKept={} ledgerDna={}", screen, skipped, kept, ledger.Dna(0)));
				}

				// A Cash Out, then the user leaves before any web API call commits it: a Blaze logout drives the real
				// User::Logout (RemoveUser, CommitRewardsOnLeave, Save) and the account file is read back from the
				// disk: with SAVE_REWARDS off the grant stays waiting and the file keeps its DNA; on, the logout
				// commits it once, saves it (the file's DNA grows by the vote's) after the .pre-loot copy. The server
				// exit's loop (Application::OnExit) calls the same CommitRewardsOnLeave for every user; it runs
				// after a check's exit, so only the helper and the logout are driven here.
				void CheckLeaveCommitsTheRewards() {
					auto run = StartLevel(1, ContinueOn(), "campaign-leave", false);
					auto& game = *run->game;
					Deploy(*run);
					Arrive(*run);
					Run(*run, 200);
					game.GetRewardLedger().AddDna(0, 9);
					auto won = PlayAndWin(*run, false);
					game.GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
					(void)GetApp().GetSporeNetForCheck();
					auto& user = *run->user;
					const size_t pending = user.get_rewards().Pending();
					const bool saved = user.Save();
					const auto file = std::filesystem::path(user.FilePath());
					const auto fileDna = [&file]() -> int64_t {
						pugi::xml_document document;
						if (!document.load_file(file.c_str())) {
							return -1;
						}
						return document.child("user").child("account").child("dna").text().as_llong(-1);
					};
					const int64_t dnaBefore = fileDna();
					const auto voteDna = static_cast<int64_t>(At<uint32_t>(won.vote, 0x55));

					const auto keep = Config::Get(ConfigKey::CONFIG_SAVE_REWARDS);
					Config::Set(ConfigKey::CONFIG_SAVE_REWARDS, "false");
					const auto whenOff = user.CommitRewardsOnLeave("check leave");
					const bool offKept = user.get_rewards().Pending() == pending && fileDna() == dnaBefore;
					Config::Set(ConfigKey::CONFIG_SAVE_REWARDS, "true");
					user.Logout();
					const bool committed = user.get_rewards().Pending() == 0;
					const int64_t dnaAfter = fileDna();
					const auto again = user.CommitRewardsOnLeave("check leave");
					Config::Set(ConfigKey::CONFIG_SAVE_REWARDS, keep);

					std::error_code error;
					auto preLoot = file;
					preLoot += ".pre-loot";
					const bool inCheckFolder = file.parent_path().filename() == "check" && std::filesystem::exists(file, error);
					const bool preLootMade = std::filesystem::exists(preLoot, error);
					Report("campaign-leave-commits-the-rewards", won.vote.size() == 0x151 && pending == 1 && saved && dnaBefore >= 0 && voteDna > 0 &&
						whenOff == 0 && offKept && committed && dnaAfter == dnaBefore + voteDna && again == 0 && inCheckFolder && preLootMade,
						std::format("pending={} offApplied={} offKept={} logoutCommitted={} fileDna={}->{} voteDna={} again={} preLoot={} file={}", pending,
							whenOff, offKept, committed, dnaBefore, dnaAfter, voteDna, again, preLootMade, inCheckFolder ? "storage/check" : file.string()));
				}

				// The 2026-11-29 play test, offline (docs/campaign.md "When a game goes"): two missions of one player in one
				// server run. Mission 1 is 1-1 won with CHAIN_CONTINUE off; the player leaves (Blaze removePlayer) before
				// the game has read the client's Cash Out ([02], then its [04]), the hardest order (the client's own
				// is [02], [04], removePlayer, exitGame, disconnect); the client then disconnects from RakNet and the web
				// API commits the rewards after the game is gone. Mission 2 is made as ResetDedicatedServer makes it, for
				// the same player. Both claim the client's UDP port 35910 (the checks open no socket, so the port is
				// only the games' field): today the second's Startup failed and its client reached the first's
				// Instance. GameManager's posts to the Blaze/HTTP thread go to a queue the check runs itself (no
				// io_context runs in a check). No server of a game GameManager removed is touched (LiveServer), so a
				// mutation run reads wrong instead of crashing.
				struct Posted {
					std::vector<std::function<void()>> work;
					size_t Run() {
						auto now = std::move(work);
						work.clear();
						for (auto& item : now) {
							item();
						}
						return now.size();
					}
				};

				static constexpr uint16_t clientPort = 35910;

				// A game made for the persona as ResetDedicatedServer makes it, with no level (enough for its
				// removal): the client's port, the world, the offline client of `user`.
				static InstancePtr MakeMission(int64_t persona, const SporeNet::UserPtr& user) {
					auto game = GameManager::CreateGameFor(persona);
					game->GetInfo().hostNetwork.exip.port = clientPort;
					game->CreateWorld();
					game->StartOffline(user, [](std::string_view) {});
					return game;
				}

				// The game's server while GameManager still has the game; null once it was removed (Stop).
				static RakNet::Server* LiveServer(const InstancePtr& game) {
					return game && GameManager::GetGame(game->GetId()) == game && !game->IsStoppedForCheck() ? &game->GetServer() : nullptr;
				}

				static bool Removed(const InstancePtr& game) {
					return game && GameManager::GetGame(game->GetId()) == nullptr && game->IsStoppedForCheck() &&
						!GameManager::GetRosterForCheck().Has(game->GetId());
				}

				static std::string Ids(const std::vector<uint32_t>& ids) {
					std::string text;
					for (const auto id : ids) {
						text += std::format("{}{}", text.empty() ? "" : ",", id);
					}
					return text.empty() ? "none" : text;
				}

				void CheckSecondMissionIsAFreshGame() {
					auto posted = std::make_shared<Posted>();
					GameManager::SetPosterForCheck([posted](std::function<void()> work) { posted->work.push_back(std::move(work)); });
					const auto keepKey = Config::Get(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY);
					Config::Set(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY, "true");
					const int64_t persona = 290001;
					Instance::CampaignKeys keys;
					keys.chainContinue = false;
					// Every game made here, removed at the end whatever a mutation run left.
					std::vector<uint32_t> made;
					const auto& roster = GameManager::GetRosterForCheck();

					// Mission 1, won.
					auto run = StartLevel(1, keys, "campaign-two-missions", false, 0, 1, {}, persona);
					const auto firstId = run->game->GetId();
					made.push_back(firstId);
					run->game->GetInfo().hostNetwork.exip.port = clientPort;
					const bool inRoster = roster.PlayerCount(firstId) == 1;
					Deploy(*run);
					Arrive(*run);
					Run(*run, 200);
					run->game->GetRewardLedger().AddDna(0, 13);
					auto won = PlayAndWin(*run, false);
					auto& user = *run->user;
					const auto voteDna = won.vote.size() == 0x151 ? static_cast<int64_t>(At<uint32_t>(won.vote, 0x55)) : -1;

					// removePlayer before the game read the Cash Out: it stays while its client is connected, within the grace.
					const auto leftAt = utils::get_milliseconds();
					GameManager::RemovePlayer(firstId, persona);
					auto* firstServer = LiveServer(run->game);
					const bool closeAsked = firstServer && firstServer->CloseRequested();
					bool stays = firstServer && closeAsked && roster.WasLeft(firstId);
					stays = stays && !firstServer->UpdateClose(leftAt) && !firstServer->UpdateClose(leftAt + GameClose::graceMs / 2) &&
						posted->work.empty() && LiveServer(run->game);
					Report("campaign-left-game-waits-for-its-client", inRoster && stays,
						std::format("inRoster={} keptWhileConnected={} closeRequested={} posted={}", inRoster, stays, closeAsked, posted->work.size()));

					// The Cash Out it had not read yet, and the client's ask for the block.
					std::vector<uint8_t> firstBlock;
					if (auto* server = LiveServer(run->game)) {
						server->HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
						server->HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 4 });
						firstBlock = LastBytes(*run, RakNet::PacketID::ChainCashOutMsgs);
					}
					const size_t handOvers = Count(*run, "LOOT hand-over player=0 dna=");
					const size_t pending = user.get_rewards().Pending();

					// The client disconnects from RakNet: the game goes, through the Blaze/HTTP thread.
					bool ready = false;
					if (auto* server = LiveServer(run->game)) {
						server->DisconnectOfflineForCheck();
						ready = server->UpdateClose(leftAt + 1);
					}
					const size_t postedCount = posted->work.size();
					const size_t ran = posted->Run();
					const bool removed = Removed(run->game);
					std::weak_ptr<Instance> firstWeak = run->game;
					if (removed) {
						run->game.reset();
					}
					const bool freed = firstWeak.expired();
					Report("campaign-left-game-is-removed-when-its-client-goes", ready && postedCount == 1 && ran == 1 && removed && freed,
						std::format("ready={} posted={} ran={} removed={} instanceFreed={}", ready, postedCount, ran, removed, freed));

					// exitGame's commit, after the game is gone.
					const bool saved = user.Save();
					const int64_t dnaBefore = user.get_account().dna;
					const auto applied = user.CommitRewards(true, "check exitGame");
					const int64_t dnaAfterCommit = user.get_account().dna;

					// Mission 2, made as ResetDedicatedServer makes it, for the same player.
					auto second = StartLevel(1, keys, "campaign-two-missions", false, 0, 1, {}, persona, run->user);
					auto& game2 = *second->game;
					const auto secondId = game2.GetId();
					made.push_back(secondId);
					game2.GetInfo().hostNetwork.exip.port = clientPort;
					const auto onPort = GameManager::GamesOnPortForCheck(clientPort);
					const bool aloneOnPort = onPort == std::vector<uint32_t> { secondId } && secondId != firstId;
					std::array<uint8_t, CashOutBlock::size> zero {};
					const bool freshBlock = CashOutDigest(game2.GetCashOutData().Bytes()) == CashOutDigest(zero);
					const bool freshChain = !game2.GetChainData().IsCompleted() && game2.GetRewardLedger().Dna(0) == 0 &&
						!game2.GetRewardLedger().HandedOver(0);
					// Its own vote before a run, from the ship as the real client asks for it.
					EnterShip(*second);
					const auto vote2 = AskForVote(*second);
					const bool preRunVote = vote2.size() == 0x151 && At<uint32_t>(vote2, 0x00) == utils::hash_id("zelems_1.Level") &&
						At<uint8_t>(vote2, 0x10) == 0;
					const bool firstVoteWasAfterWin = won.vote.size() == 0x151 && At<uint32_t>(won.vote, 0x00) == 1 && At<uint8_t>(won.vote, 0x10) == 1;
					// The [02] the user clicked in game 2 today, from the ship: no hand-over, and its [04] gets this
					// game's own (empty) block, not mission 1's.
					const size_t strayTrace = second->trace->size();
					game2.GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
					game2.GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 4 });
					const auto secondBlock = LastBytes(*second, RakNet::PacketID::ChainCashOutMsgs);
					const bool strayKept = Count(*second, "LOOT hand-over client=0 skipped=not at the vote after a win", strayTrace) == 1 &&
						Count(*second, "LOOT hand-over player=0 dna=", strayTrace) == 0 && user.get_rewards().Pending() == 0;
					const bool otherBlock = secondBlock.size() == 1 + CashOutBlock::size && firstBlock.size() == 1 + CashOutBlock::size &&
						secondBlock != firstBlock;
					Report("campaign-second-mission-is-a-fresh-game", second->loaded && aloneOnPort && freshBlock && freshChain && preRunVote &&
						firstVoteWasAfterWin && strayKept && otherBlock,
						std::format("first={} second={} gamesOnPort={} freshCashOut={} freshChain={} preRunVote={} firstVoteAfterWin={} strayCashOutKept={} ownBlock={}",
							firstId, secondId, Ids(onPort), freshBlock, freshChain, preRunVote, firstVoteWasAfterWin, strayKept, otherBlock));

					// Mission 1's rewards: handed over once by the Cash Out read after the leave, committed once after the
					// game went (exitGame), and nothing more at getAccount after mission 2.
					const auto again = user.CommitRewards(true, "check getAccount");
					const bool once = handOvers == 1 && pending == 1 && saved && applied == 1 && again == 0 && voteDna > 0 &&
						dnaAfterCommit == dnaBefore + voteDna && user.get_account().dna == dnaAfterCommit;
					Report("campaign-first-mission-rewards-committed-once", once,
						std::format("handOvers={} pending={} applied={} again={} dna={}->{} voteDna={}", handOvers, pending, applied, again, dnaBefore,
							user.get_account().dna, voteDna));

					// Mission 2 left with its client still connected (no RakNet disconnect): the next mission's
					// ResetDedicatedServer removes it at once.
					GameManager::RemovePlayer(secondId, persona);
					const bool secondWaits = GameManager::GetGame(secondId) != nullptr;
					auto third = MakeMission(persona, run->user);
					const auto thirdId = third->GetId();
					made.push_back(thirdId);
					const auto sweptPort = GameManager::GamesOnPortForCheck(clientPort);
					const bool swept = secondWaits && Removed(second->game) && sweptPort == std::vector<uint32_t> { thirdId };
					Report("campaign-left-game-swept-at-the-next-mission", swept,
						std::format("waitedFirst={} sweptAtNewGame={} gamesOnPort={}", secondWaits, swept, Ids(sweptPort)));

					// Mission 3 left, its client never disconnecting: removed once the grace is over.
					const auto thirdLeftAt = utils::get_milliseconds();
					GameManager::RemovePlayer(thirdId, persona);
					bool beforeGrace = false;
					bool atGrace = false;
					if (auto* server = LiveServer(third)) {
						beforeGrace = !server->UpdateClose(thirdLeftAt + GameClose::graceMs - 100) && posted->work.empty();
						atGrace = server->UpdateClose(thirdLeftAt + GameClose::graceMs + 100);
					}
					const size_t graceRan = posted->Run();
					const bool graceRemoved = Removed(third);
					Report("campaign-left-game-removed-after-the-grace", beforeGrace && atGrace && graceRan == 1 && graceRemoved,
						std::format("keptBeforeGrace={} readyAtGrace={} ran={} removed={}", beforeGrace, atGrace, graceRan, graceRemoved));

					// The client's joinGame at login: of a removed game, and of one every player left that is still
					// waiting for its client. Both get none (the client then gets no answer, as on a fresh server).
					const bool removedNone = GameManager::JoinGame(firstId, persona) == nullptr;
					auto fourth = MakeMission(persona, run->user);
					const auto fourthId = fourth->GetId();
					made.push_back(fourthId);
					GameManager::RemovePlayer(fourthId, persona);
					const bool fourthWaiting = GameManager::GetGame(fourthId) != nullptr;
					const bool leftNone = GameManager::JoinGame(fourthId, persona) == nullptr;
					const bool fourthGone = Removed(fourth);
					Report("campaign-rejoin-of-a-left-game-finds-none", removedNone && fourthWaiting && leftNone && fourthGone,
						std::format("removedGame={} leftGameWaiting={} leftGameRefused={} leftGameRemoved={}", removedNone, fourthWaiting, leftNone, fourthGone));

					// With CHAIN_CONTINUE on, the vote after a win cashes out at its countdown's end: a player who left
					// at that vote, client still connected, keeps the game until the countdown hands the rewards over.
					{
						auto keysOn = ContinueOn();
						keysOn.voteSeconds = 1;
						auto fifth = StartLevel(1, keysOn, "campaign-two-missions-vote", false, 0, 1, {}, persona + 1);
						made.push_back(fifth->game->GetId());
						auto won5 = PlayAndWin(*fifth, true);
						const auto leftAt5 = utils::get_milliseconds();
						GameManager::RemovePlayer(fifth->game->GetId(), persona + 1);
						bool held = false;
						if (auto* server = LiveServer(fifth->game)) {
							held = server->HandOverCouldStillCome() && !server->UpdateClose(leftAt5 + 2 * GameClose::graceMs) && posted->work.empty();
						}
						if (LiveServer(fifth->game)) {
							RunVotes(*fifth, 1400);
						}
						const bool handedOver = Count(*fifth, "VOTE timeout client=0 action=cashout") == 1 &&
							Count(*fifth, "LOOT hand-over player=0 dna=") == 1 && fifth->user->get_rewards().Pending() == 1;
						bool then = false;
						if (auto* server = LiveServer(fifth->game)) {
							then = !server->HandOverCouldStillCome() && server->UpdateClose(leftAt5 + 2 * GameClose::graceMs);
						}
						then = then && posted->Run() == 1 && Removed(fifth->game);
						Report("campaign-left-game-waits-for-the-vote-countdown", won5.vote.size() == 0x151 && held && handedOver && then,
							std::format("keptWhileTheCountdownRuns={} countdownHandedOver={} removedAfter={}", held, handedOver, then));
					}

					// GAME_REMOVE_WHEN_EMPTY off: as before. The left game runs on (no close asked, nothing posted), the next
					// mission does not remove it (two games on the port), and a joinGame finds it again.
					Config::Set(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY, "false");
					const auto portBefore = GameManager::GamesOnPortForCheck(clientPort);
					auto sixth = MakeMission(persona, run->user);
					const auto sixthId = sixth->GetId();
					made.push_back(sixthId);
					GameManager::RemovePlayer(sixthId, persona);
					bool noClose = false;
					if (auto* server = LiveServer(sixth)) {
						server->DisconnectOfflineForCheck();
						noClose = !server->CloseRequested() && !server->UpdateClose(utils::get_milliseconds() + 2 * GameClose::graceMs) &&
							posted->work.empty();
					}
					auto seventh = MakeMission(persona, run->user);
					made.push_back(seventh->GetId());
					auto expectPort = portBefore;
					expectPort.push_back(sixthId);
					expectPort.push_back(seventh->GetId());
					const auto offPort = GameManager::GamesOnPortForCheck(clientPort);
					const bool kept = LiveServer(sixth) && offPort == expectPort;
					const bool rejoined = GameManager::JoinGame(sixthId, persona) == sixth;
					Config::Set(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY, keepKey);
					Report("campaign-game-kept-with-remove-when-empty-off", noClose && kept && rejoined,
						std::format("noClose={} keptAndSharingThePort={} gamesOnPort={} rejoined={}", noClose, kept, Ids(offPort), rejoined));

					for (const auto id : made) {
						GameManager::RemoveGame(id);
					}
					GameManager::SetPosterForCheck({});
				}

				// The login and logout leave paths (AuthComponent::LoginPersona and Logout, api.account.logout: all call
				// GameManager::LeaveAllGames; the Blaze and web requests themselves cannot be made offline). A client that
				// crashed or was closed at the vote after a win, CHAIN_CONTINUE on: no removePlayer came, RakNet keeps
				// its connection (it never times one out here), and the between-levels countdown runs. The user's next
				// login takes the player out of that game: left, its close asked for, the user with no game, the
				// Instance without the player (offline, so at once; a served game does it on its own thread), and kept
				// while the countdown could still hand the rewards over. The login's joinGame of that game then removes
				// it: the client cashes out as the game stops, as at the countdown's end, and the rewards are committed
				// once (base5 kept the game, and its countdown handed them over). Then a logout of a user still in a
				// game whose client disconnects: removed through the real io_context (the Blaze/HTTP thread's; no thread
				// runs it in a check, so the check polls it), not the check's own poster.
				void CheckLoginAndLogoutLeaveTheirGames() {
					auto posted = std::make_shared<Posted>();
					GameManager::SetPosterForCheck([posted](std::function<void()> work) { posted->work.push_back(std::move(work)); });
					const auto keepKey = Config::Get(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY);
					Config::Set(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY, "true");
					const int64_t persona = 290101;
					const auto& roster = GameManager::GetRosterForCheck();
					std::vector<uint32_t> made;

					// The crashed client, at the vote after 1-1 with its countdown (150 s) running.
					auto run = StartLevel(1, ContinueOn(), "campaign-crashed-client", false, 0, 1, {}, persona);
					const auto id = run->game->GetId();
					made.push_back(id);
					run->user->set_game(run->game);
					Deploy(*run);
					Arrive(*run);
					Run(*run, 200);
					run->game->GetRewardLedger().AddDna(0, 11);
					auto won = PlayAndWin(*run, false);
					const auto voteDna = won.vote.size() == 0x151 ? static_cast<int64_t>(At<uint32_t>(won.vote, 0x55)) : -1;
					auto* server = LiveServer(run->game);
					const bool countdown = server && server->HandOverCouldStillCome();
					const bool playerIn = run->game->GetPlayer(persona) != nullptr && roster.PlayerCount(id) == 1;

					// The next login.
					const auto loginAt = utils::get_milliseconds();
					GameManager::LeaveAllGames(run->user, "check: a new login");
					const bool left = roster.WasLeft(id) && roster.GamesOf(persona).empty();
					const bool closeAsked = server && server->CloseRequested();
					const bool noGame = run->user->get_game() == nullptr;
					const bool forgotten = run->game->GetPlayer(persona) == nullptr;
					const bool kept = server && !server->UpdateClose(loginAt + 2 * GameClose::graceMs) && posted->work.empty() &&
						LiveServer(run->game) != nullptr;
					Report("campaign-login-leaves-the-game-of-a-crashed-client", voteDna > 0 && countdown && playerIn && left && closeAsked && noGame &&
						forgotten && kept,
						std::format("countdownRuns={} playerIn={} left={} closeRequested={} userHasNoGame={} instanceForgotPlayer={} keptForTheCountdown={}",
							countdown, playerIn, left, closeAsked, noGame, forgotten, kept));

					// The login's joinGame of that game.
					const bool saved = run->user->Save();
					const size_t traceAt = run->trace->size();
					const size_t pendingBefore = run->user->get_rewards().Pending();
					const int64_t dnaBefore = run->user->get_account().dna;
					const bool refused = GameManager::JoinGame(id, persona) == nullptr;
					const bool removed = Removed(run->game);
					const size_t closeCashOuts = Count(*run, "VOTE close client=0 action=cashout", traceAt);
					const size_t handOvers = Count(*run, "LOOT hand-over player=0 dna=", traceAt);
					const size_t pending = run->user->get_rewards().Pending();
					const auto applied = run->user->CommitRewards(true, "check getAccount");
					const auto again = run->user->CommitRewards(true, "check getAccount");
					const int64_t dnaAfter = run->user->get_account().dna;
					Report("campaign-left-game-in-its-countdown-hands-over-when-removed", saved && refused && removed && closeCashOuts == 1 &&
						handOvers == 1 && pendingBefore == 0 && pending == 1 && applied == 1 && again == 0 && dnaAfter == dnaBefore + voteDna,
						std::format("joinRefused={} removed={} closeCashOuts={} handOvers={} pending={}->{} applied={} again={} dna={}->{} voteDna={}",
							refused, removed, closeCashOuts, handOvers, pendingBefore, pending, applied, again, dnaBefore, dnaAfter, voteDna));

					// A logout of a user still in a game, then its client's RakNet disconnect.
					auto user = std::make_shared<SporeNet::User>("campaign-logout");
					user->get_account().id = persona + 1;
					user->ResetSquads();
					auto game = MakeMission(persona + 1, user);
					const auto gameId = game->GetId();
					made.push_back(gameId);
					user->set_game(game);
					GameManager::SetPosterForCheck({});
					GameManager::LeaveAllGames(user, "check: logout");
					auto* gameServer = LiveServer(game);
					const bool asked = gameServer && gameServer->CloseRequested() && roster.WasLeft(gameId) && user->get_game() == nullptr;
					bool ready = false;
					if (gameServer) {
						gameServer->DisconnectOfflineForCheck();
						ready = gameServer->UpdateClose(utils::get_milliseconds());
					}
					auto& io = GetApp().get_io_service();
					io.restart();
					const size_t ran = io.poll();
					const bool gone = Removed(game);
					Report("campaign-logout-leaves-its-game-through-the-blaze-thread", asked && ready && ran >= 1 && gone && posted->work.empty(),
						std::format("left={} readyAtDisconnect={} ioHandlersRan={} removed={} checkPosterUnused={}", asked, ready, ran, gone,
							posted->work.empty()));

					Config::Set(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY, keepKey);
					for (const auto gid : made) {
						GameManager::RemoveGame(gid);
					}
					GameManager::SetPosterForCheck({});
				}

				// Subtype 1 goes again 2 s after the vote's data (the planet screen is up by then), with what is left.
				void CheckVoteCountdownResent() {
					auto run = StartLevel(1, ContinueOn(), "campaign-resend", false);
					auto won = PlayAndWin(*run, true);
					auto& server = run->game->GetServer();
					const auto firstBytes = LastBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1);
					const float first = firstBytes.size() >= 5 ? At<float>(firstBytes, 1) : -1.f;
					const size_t from = run->bytes->size();
					Run(*run, 1000);
					server.UpdateVotes(run->game->GetTime());
					const bool notYet = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1, from) == 0;
					Run(*run, 1200);
					server.UpdateVotes(run->game->GetTime());
					const auto again = LastBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1);
					const float left = again.size() >= 5 ? At<float>(again, 1) : -1.f;
					const bool resent = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1, from) == 1 && left > 145.f && left < 148.5f;
					Report("campaign-vote-countdown-resent", won.vote.size() == 0x151 && first > 149.f && first <= 150.f && notYet && resent,
						std::format("first={:.2f} notBefore2s={} resent={} left={:.2f}", first, notYet, resent, left));
				}

				// Runs the instance and the server's vote countdowns together, as the server loop does.
				static void RunVotes(CampaignGame& run, int milliseconds) {
					for (int waited = 0; waited < milliseconds; waited += 100) {
						Run(run, 100);
						run.game->GetServer().UpdateVotes(run.game->GetTime());
					}
				}

				// Before a run, from the state the real client is in (Spaceship: the connection, then its DebugPing
				// answer in the ship, then ChainPlayerMsgs [00]). By default (CHAIN_DEPLOY_TIMEOUT off) the server
				// sends subtype 1 once and does nothing at 0, as before. With the key on for this instance (the
				// positive control) it resends 2 s in and deploys at 0.
				void CheckPreRunVoteWaitsByDefault() {
					std::string details;
					bool good = true;
					for (const bool deploy : { false, true }) {
						auto keys = ContinueOn();
						keys.preRunSeconds = deploy ? 3 : 1;
						if (deploy) {
							keys.deployTimeout = true;
						}
						auto run = StartLevel(1, keys, std::format("campaign-prerun-{}", deploy), false);
						auto& server = run->game->GetServer();
						EnterShip(*run);
						// The game clock (Instance::GetTime) moves only in Update, which the server loop runs all the
						// time; here the level's load would leave it seconds behind when the countdown starts.
						Run(*run, 100);
						const auto client = server.GetClient(uint8_t { 0 });
						const bool inShip = client && client->GetGameState() == GameState::Spaceship;
						const size_t fromBytes = run->bytes->size();
						server.HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 0 });
						const size_t from = run->packets->size();
						RunVotes(*run, 2300);
						// The first subtype 1 is the answer to [00]; any more are the server's resends.
						const size_t sent = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1, fromBytes);
						const size_t resends = sent > 0 ? sent - 1 : 0;
						const bool deployedEarly = Find(*run->packets, "GamePrepareForStart", from) != run->packets->size();
						RunVotes(*run, 1200);
						const bool deployed = Find(*run->packets, "GamePrepareForStart", from) != run->packets->size();
						const bool stillInShip = client && client->GetGameState() == GameState::Spaceship;
						const bool one = inShip && !deployedEarly && (deploy ? resends == 1 && deployed && !stillInShip &&
							Count(*run, "VOTE timeout client=0 action=deploy") == 1 : resends == 0 && !deployed && stillInShip);
						good = good && one;
						details += std::format(" deployKey={}:startedInShip={}:resends={}:deployed={}:stillInShip={}", deploy, inShip, resends, deployed,
							stillInShip);
					}
					Report("campaign-pre-run-vote-waits-by-default", good, details);
				}

				// CHAIN_CONTINUE off, the vote after a won level counts as it always did: one subtype 1 of 30 s
				// (here the check's 1 s), no resend, nothing at 0 (base4), whatever CHAIN_VOTE_TIMEOUT says.
				void CheckVoteTimingWithContinueOff() {
					Instance::CampaignKeys keys;
					keys.chainContinue = false;
					keys.voteTimeout = true;
					auto run = StartLevel(1, keys, "campaign-timing-off", false);
					auto won = PlayAndWin(*run, true);
					const auto first = LastBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1);
					const float seconds = first.size() >= 5 ? At<float>(first, 1) : -1.f;
					// Subtype 1 since the level's end (ChainGame 0): the vote's own answer only.
					size_t endAt = 0;
					for (size_t i = 0; i < run->bytes->size(); ++i) {
						endAt = (*run->bytes)[i].first == static_cast<uint8_t>(RakNet::PacketID::ChainGameMsgs) ? i : endAt;
					}
					const size_t sentBefore = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1, endAt);
					const size_t from = run->bytes->size();
					RunVotes(*run, 2500);
					const auto client = run->game->GetServer().GetClient(uint8_t { 0 });
					const bool resent = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 1, from) > 0;
					const bool cashedOut = CountBytes(*run, RakNet::PacketID::ChainVoteMsgs, 2, from) > 0;
					const bool voting = client && client->GetGameState() == GameState::ChainVoting;
					Report("campaign-vote-timing-with-continue-off", won.vote.size() == 0x151 && seconds > 29.f && seconds <= 30.f &&
						sentBefore == 1 && !resent && !cashedOut && voting,
						std::format("seconds={:.2f} subtype1Sent={} resent={} cashedOut={} stillVoting={}", seconds, sentBefore, resent, cashedOut, voting));
				}

				// 1-1 ended the way the player ends it: the boss dead, RETURN TO SHIP (PlayerStatusUpdate {0x20,
				// 1.0}), BeamOutModifier undeploys the hero, and LevelComplete follows from UpdateReturnToShip.
				// Continue at once, with whatever of the beam-out is still live: 1-2 starts clean.
				void CheckContinueAfterReturnToShip() {
					auto run = StartLevel(1, ContinueOn(), "campaign-beamout", false);
					Deploy(*run);
					Arrive(*run);
					Run(*run, 400);
					const auto player = run->Player();
					if (player) {
						player->SetCatalyst(Catalyst(CatalystType::Damage, CatalystRarity::Common, false), 0);
					}
					auto won = PlayAndWin(*run, false, true);
					const bool beamed = Count(*run, "BEAMOUT player=0 object=") == 1 && Count(*run, "UNDEPLOY object=") > 0 && Count(*run, "LEVEL complete") == 1;
					const bool voteNext = At<uint32_t>(won.vote, 0x04) == 2 && At<uint32_t>(won.vote, 0x49) == 5;
					auto move = ContinueAndCheck(*run, won, 2, "zelems_3");
					const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
					const bool heroOut = hero && hero->IsVisible() && !hero->IsInSquadReserve();
					Report("campaign-continue-after-return-to-ship", beamed && voteNext && move.good && heroOut,
						std::format("beamedOut={} beamOutMs={} voteNamesNext={} heroDeployedVisible={} {}", beamed, won.endMs, voteNext, heroOut, move.details));
				}

				// SAVE_PROGRESSION, the MapRoom's way on (docs/loot.md), with CHAIN_CONTINUE off as the user plays: a won
				// 1-1's Cash Out commits chain_progression 1 into the saved check account file (the MapRoom then offers
				// 1-2); a second 1-1 keeps 1 (nothing lowered or raised); 1-2, started at 1 as that MapRoom offers it,
				// commits 2. Each step is the account the last one saved: a new game, its Cash Out, the web API's commit.
				void CheckCashOutRaisesChainProgression() {
					Instance::CampaignKeys keys;
					keys.chainContinue = false;
					const std::string name = "campaign-progression";
					RemoveCheckAccount(name);
					struct Step {
						uint32_t index = 0;
						size_t pending = 0;
						size_t applied = 0;
						bool line = false;
						uint32_t account = 0;
						int64_t file = -1;
					};
					const auto play = [&](uint32_t index, uint32_t progression) {
						Step step;
						step.index = index;
						auto run = StartLevel(index, keys, name, false, progression);
						(void)PlayAndWin(*run, true);
						run->game->GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
						auto& user = *run->user;
						step.pending = user.get_rewards().Pending();
						step.line = HandOverCarries(*run, index);
						// The account file exists before its first reward, as a player's does.
						(void)user.Save();
						step.applied = user.CommitRewards(true, "check");
						step.account = user.get_account().chainProgression;
						step.file = FileProgression(user);
						return step;
					};
					const auto first = play(1, 0);
					const auto replay = play(1, first.file < 0 ? 0 : static_cast<uint32_t>(first.file));
					const auto second = play(2, replay.file < 0 ? 0 : static_cast<uint32_t>(replay.file));
					const auto text = [](const Step& step) {
						return std::format("{}:pending={}:applied={}:handOverLine={}:account={}:file={}", step.index, step.pending, step.applied, step.line,
							step.account, step.file);
					};
					Report("campaign-cash-out-raises-chain-progression",
						first.pending == 1 && first.applied == 1 && first.line && first.account == 1 && first.file == 1 && replay.line &&
							replay.account == 1 && replay.file == 1 && second.line && second.account == 2 && second.file == 2,
						std::format("1-1=[{}] replay1-1=[{}] 1-2=[{}]", text(first), text(replay), text(second)));
				}

				// A won 1-1 whose chain earned nothing (no DNA, no XP, no part: as for an account at the XP cap with no
				// item rolled) still raises chain_progression: the hand-over posts a grant with only it, and the commit
				// saves it. With SAVE_PROGRESSION off that hand-over gives nothing, as before (no grant, the file at 0).
				void CheckProgressionOnlyCashOutRaisesIt() {
					struct Result {
						bool emptied = false;
						bool handedOver = false;
						size_t pending = 0;
						size_t applied = 0;
						uint32_t account = 0;
						int64_t file = -1;
						int64_t dnaGain = -1;
						size_t parts = 0;
					};
					const auto play = [&](std::optional<bool> saveProgression, const std::string& name) {
						Result result;
						Instance::CampaignKeys keys;
						keys.chainContinue = false;
						keys.saveProgression = saveProgression;
						RemoveCheckAccount(name);
						auto run = StartLevel(1, keys, name, false, 0);
						(void)PlayAndWin(*run, true);
						auto& ledger = run->game->GetRewardLedger();
						ledger.SetXpGain(0, 0);
						ledger.StageCashOut(0, {});
						result.emptied = ledger.Dna(0) == 0 && ledger.XpGain(0) == 0 && ledger.Pickups(0).empty() && ledger.CashOutItems(0).empty();
						run->game->GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
						auto& user = *run->user;
						result.handedOver = Count(*run, "LOOT hand-over player=0 dna=0 xp=0 parts=0") == 1;
						result.pending = user.get_rewards().Pending();
						const auto partsBefore = user.get_parts().size();
						const auto dnaBefore = static_cast<int64_t>(user.get_account().dna);
						(void)user.Save();
						result.applied = user.CommitRewards(true, "check");
						result.account = user.get_account().chainProgression;
						result.file = FileProgression(user);
						result.dnaGain = static_cast<int64_t>(user.get_account().dna) - dnaBefore;
						result.parts = user.get_parts().size() - partsBefore;
						return result;
					};
					const auto on = play(std::nullopt, "campaign-progression-only");
					const auto off = play(false, "campaign-progression-only-off");
					const auto text = [](const Result& result) {
						return std::format("emptied={}:handOver={}:pending={}:applied={}:account={}:file={}:dnaGain={}:parts={}", result.emptied,
							result.handedOver, result.pending, result.applied, result.account, result.file, result.dnaGain, result.parts);
					};
					Report("campaign-progression-only-cash-out-raises-it",
						on.emptied && on.handedOver && on.pending == 1 && on.applied == 1 && on.account == 1 && on.file == 1 && on.dnaGain == 0 &&
							on.parts == 0 && off.emptied && !off.handedOver && off.pending == 0 && off.applied == 0 && off.account == 0 && off.file == 0,
						std::format("on=[{}] off=[{}]", text(on), text(off)));
				}

				// CHAIN_CONTINUE on: 1-1 won, Continue, 1-2 lost (the squad wipe's Game Over). The run's rewards go, as
				// before (FailLevel clears the ledger), but the level it won stays won (INFERRED, the choice that
				// cannot lose the player's progress): one grant with only chain_progression 1 waits, and the commit
				// raises the account to 1 with its DNA and parts as they were. SAVE_PROGRESSION off: nothing waits.
				void CheckLostRunKeepsWonProgression() {
					struct Result {
						bool moved = false;
						bool gameOver = false;
						bool traced = false;
						size_t pending = 0;
						uint32_t account = 0;
						int64_t file = -1;
						int64_t dnaGain = -1;
						size_t parts = 0;
					};
					const auto play = [&](std::optional<bool> saveProgression, const std::string& name) {
						Result result;
						auto keys = ContinueOn();
						keys.saveProgression = saveProgression;
						RemoveCheckAccount(name);
						auto run = StartLevel(1, keys, name, false, 0);
						auto& game = *run->game;
						auto& ledger = game.GetRewardLedger();
						Deploy(*run);
						Arrive(*run);
						Run(*run, 200);
						ledger.AddDna(0, 7);
						(void)PlayAndWin(*run, false);
						const size_t traceAt = run->trace->size();
						Deploy(*run, false);
						Arrive(*run);
						Run(*run, 300);
						result.moved = game.GetChainData().GetLevelIndex() == 2 && Count(*run, "LEVEL next from=1 index=2", traceAt) == 1;
						ledger.AddDna(0, 5);
						game.FailLevelForCheck();
						const auto client = game.GetServer().GetClient(uint8_t { 0 });
						result.gameOver = client && client->GetGameState() == GameState::GameOver && ledger.Dna(0) == 0;
						result.traced = Count(*run, "LOOT progression kept after a loss player=0 chain_progression=1") == 1 &&
							Count(*run, "LOOT hand-over player=0") == 0;
						auto& user = *run->user;
						result.pending = user.get_rewards().Pending();
						const auto dnaBefore = static_cast<int64_t>(user.get_account().dna);
						const auto partsBefore = user.get_parts().size();
						(void)user.Save();
						(void)user.CommitRewards(true, "check");
						result.account = user.get_account().chainProgression;
						result.file = FileProgression(user);
						result.dnaGain = static_cast<int64_t>(user.get_account().dna) - dnaBefore;
						result.parts = user.get_parts().size() - partsBefore;
						return result;
					};
					const auto on = play(std::nullopt, "campaign-lost-run");
					const auto off = play(false, "campaign-lost-run-off");
					const auto text = [](const Result& result) {
						return std::format("moved={}:gameOver={}:traced={}:pending={}:account={}:file={}:dnaGain={}:parts={}", result.moved,
							result.gameOver, result.traced, result.pending, result.account, result.file, result.dnaGain, result.parts);
					};
					Report("campaign-lost-run-keeps-won-progression",
						on.moved && on.gameOver && on.traced && on.pending == 1 && on.account == 1 && on.file == 1 && on.dnaGain == 0 && on.parts == 0 &&
							off.moved && off.gameOver && off.pending == 0 && off.account == 0 && off.file == 0,
						std::format("on=[{}] off=[{}]", text(on), text(off)));
				}

				// SAVE_PROGRESSION_AT_LEAVE, CHAIN_CONTINUE on: 1-1 won, Continue, 1-2 quit from the menu, as in play test 2
				// of 2026-11-29 (Blaze removePlayer, then the logout, whose commit comes after it). The removePlayer itself
				// posts one grant with only chain_progression 1 (the run's DNA lost, as at a Game Over), nothing more comes
				// as the game goes, and the commit raises the account to 1 with its DNA and parts as they were. The same
				// with GAME_REMOVE_WHEN_EMPTY off (the stale game, its player removed on the caller's thread). A won 1-1
				// cashed out, then left: the Cash Out's hand-over only. A leave at the vote after the won 1-1 posts
				// nothing, and the Cash Out the game reads after it (the client's [02] before its removePlayer) hands over
				// once with chain_progression 1. The key off: nothing waits (the round-5 merge's behaviour).
				void CheckQuitAfterContinueKeepsWonProgression() {
					enum class Mode { Quit, Stale, CashedOut, AtVote, Off };
					struct Result {
						bool moved = false;
						bool left = false;
						size_t pendingAtLeave = 0;
						bool removed = false;
						size_t kept = 0;
						size_t handOvers = 0;
						bool handOverCarries = false;
						size_t pending = 0;
						uint32_t account = 0;
						int64_t file = -1;
						int64_t dnaGain = -1;
						size_t parts = 0;
					};
					auto posted = std::make_shared<Posted>();
					GameManager::SetPosterForCheck([posted](std::function<void()> work) { posted->work.push_back(std::move(work)); });
					const auto keepKey = Config::Get(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY);
					int64_t persona = 290201;
					std::vector<uint32_t> made;
					const auto play = [&](Mode mode, const std::string& name) {
						Result result;
						const bool removeWhenEmpty = mode != Mode::Stale;
						Config::Set(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY, removeWhenEmpty ? "true" : "false");
						auto keys = ContinueOn();
						if (mode == Mode::Off) {
							keys.progressionAtLeave = false;
						}
						RemoveCheckAccount(name);
						++persona;
						auto run = StartLevel(1, keys, name, false, 0, 1, {}, persona);
						auto& game = *run->game;
						const auto id = game.GetId();
						made.push_back(id);
						run->user->set_game(run->game);
						auto& ledger = game.GetRewardLedger();
						Deploy(*run);
						Arrive(*run);
						Run(*run, 200);
						ledger.AddDna(0, 7);
						(void)PlayAndWin(*run, false);
						if (mode == Mode::CashedOut) {
							game.GetServer().HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
							result.moved = ledger.HandedOver(0);
						} else if (mode == Mode::AtVote) {
							result.moved = game.GetChainData().IsCompleted() && !ledger.HandedOver(0);
						} else {
							const size_t traceAt = run->trace->size();
							Deploy(*run, false);
							Arrive(*run);
							Run(*run, 300);
							result.moved = game.GetChainData().GetLevelIndex() == 2 && Count(*run, "LEVEL next from=1 index=2", traceAt) == 1;
							ledger.AddDna(0, 5);
						}
						auto& user = *run->user;
						(void)user.Save();
						const auto dnaBefore = static_cast<int64_t>(user.get_account().dna);
						const auto partsBefore = user.get_parts().size();

						// removePlayer (REAS 6), as the menu's quit sends it.
						GameManager::RemovePlayer(id, persona);
						result.left = game.GetPlayer(persona) == nullptr;
						result.pendingAtLeave = user.get_rewards().Pending();
						if (mode == Mode::AtVote) {
							// The Cash Out the client sent before its removePlayer, read after it.
							if (auto* server = LiveServer(run->game)) {
								server->HandleOfflinePacket(RakNet::PacketID::ChainPlayerMsgs, { 2 });
							}
						}
						if (removeWhenEmpty) {
							// The client disconnects: the game goes through the Blaze/HTTP thread's post.
							if (auto* server = LiveServer(run->game)) {
								server->DisconnectOfflineForCheck();
								(void)server->UpdateClose(utils::get_milliseconds() + 1);
							}
							(void)posted->Run();
							result.removed = Removed(run->game);
						} else {
							// The stale game goes only at the server's exit.
							GameManager::RemoveGame(id);
							result.removed = GameManager::GetGame(id) == nullptr && game.IsStoppedForCheck();
						}
						result.kept = Count(*run, "LOOT progression kept after a leave player=0 chain_progression=1");
						result.handOvers = Count(*run, "LOOT hand-over player=0 dna=");
						result.handOverCarries = HandOverCarries(*run, 1);
						result.pending = user.get_rewards().Pending();
						(void)user.CommitRewards(true, "check");
						result.account = user.get_account().chainProgression;
						result.file = FileProgression(user);
						result.dnaGain = static_cast<int64_t>(user.get_account().dna) - dnaBefore;
						result.parts = user.get_parts().size() - partsBefore;
						return result;
					};
					const auto quit = play(Mode::Quit, "campaign-quit-after-continue");
					const auto stale = play(Mode::Stale, "campaign-quit-after-continue-stale");
					const auto cashed = play(Mode::CashedOut, "campaign-quit-after-cash-out");
					const auto atVote = play(Mode::AtVote, "campaign-quit-at-the-vote");
					const auto off = play(Mode::Off, "campaign-quit-after-continue-off");
					Config::Set(ConfigKey::CONFIG_GAME_REMOVE_WHEN_EMPTY, keepKey);
					for (const auto gid : made) {
						GameManager::RemoveGame(gid);
					}
					GameManager::SetPosterForCheck({});

					const auto text = [](const Result& result) {
						return std::format("moved={}:left={}:pendingAtLeave={}:removed={}:kept={}:handOvers={}:carries1={}:pending={}:account={}:file={}:dnaGain={}:parts={}",
							result.moved, result.left, result.pendingAtLeave, result.removed, result.kept, result.handOvers, result.handOverCarries,
							result.pending, result.account, result.file, result.dnaGain, result.parts);
					};
					const auto keptAtLeave = [](const Result& result) {
						return result.moved && result.left && result.pendingAtLeave == 1 && result.removed && result.kept == 1 && result.handOvers == 0 &&
							result.pending == 1 && result.account == 1 && result.file == 1 && result.dnaGain == 0 && result.parts == 0;
					};
					const auto handedOverOnce = [](const Result& result, size_t pendingAtLeave) {
						return result.moved && result.left && result.pendingAtLeave == pendingAtLeave && result.removed && result.kept == 0 &&
							result.handOvers == 1 && result.handOverCarries && result.pending == 1 && result.account == 1 && result.file == 1 &&
							result.dnaGain == 7 && result.parts >= 1;
					};
					Report("campaign-quit-after-continue-keeps-won-progression",
						keptAtLeave(quit) && keptAtLeave(stale) && handedOverOnce(cashed, 1) && handedOverOnce(atVote, 0) && off.moved && off.left &&
							off.pendingAtLeave == 0 && off.removed && off.kept == 0 && off.handOvers == 0 && off.pending == 0 && off.account == 0 &&
							off.file == 0,
						std::format("quit=[{}] stale=[{}] cashedOut=[{}] atVote=[{}] off=[{}]", text(quit), text(stale), text(cashed), text(atVote),
							text(off)));
				}

				// The vote before a run, as the real client asks for it from the ship: [00] in Spaceship.
				static std::vector<uint8_t> AskForPreRunVote(CampaignGame& run) {
					EnterShip(run);
					return AskForVote(run);
				}

				// PRE_RUN_VOTE_FROM_LEVEL, with CHAIN_CONTINUE off as the user plays: a game created at index 2 (what
				// the MapRoom offers at chain_progression 1: CreateGame's SelectedDifficulty 2) sends a vote before
				// the run that is 1-2's: zelems_3's id and index, its prepared pool (zelems_3's own enemies), its
				// captain ZelemSpecialOne_Captain and planet agent, no VO (entry 2 has none), and its boss fight then
				// spawns that captain. With the key off: 1-1's preload constants and 2-3's reinfect_zelems, as before.
				void CheckMapRoomStartVoteIsTheLevels() {
					struct Result {
						std::vector<uint8_t> vote;
						bool loaded = false;
						bool poolIsLevels = false;
						size_t pool = 0;
						uint32_t agent = 0;
						uint32_t spawned = 0;
					};
					Level level;
					const bool levelLoaded = level.Load("1-2", "zelems_3");
					const auto play = [&](std::optional<bool> fromLevel, const std::string& name) {
						Result result;
						Instance::CampaignKeys keys;
						keys.chainContinue = false;
						keys.preRunVoteFromLevel = fromLevel;
						auto run = StartLevel(2, keys, name, false, 1);
						auto& game = *run->game;
						result.loaded = run->loaded;
						result.vote = AskForPreRunVote(*run);
						std::set<uint32_t> levelNouns;
						for (const auto* config : { &level.GetFirstTimeConfig(), &level.GetConfig() }) {
							for (const auto* classes : { &config->GetMinions(), &config->GetSpecials() }) {
								for (const auto& entry : game.GetDirectorEntries(*classes)) {
									levelNouns.insert(entry.noun);
								}
							}
						}
						result.poolIsLevels = result.vote.size() == 0x151;
						for (uint32_t i = 0; result.poolIsLevels && i < 6; ++i) {
							const auto noun = At<uint32_t>(result.vote, 0x11 + 4 * i);
							result.poolIsLevels = noun == game.GetChainData().GetEnemyNoun(i) && (noun == 0 || levelNouns.contains(noun));
							result.pool += noun != 0 ? 1 : 0;
						}
						result.poolIsLevels = result.poolIsLevels && result.pool > 0;
						// The planet agent PrepareLevel picks for difficulty 2.
						for (const auto& agent : game.GetDirectorEntries(level.GetPlanetConfig().GetAgents())) {
							if (agent.minDifficulty <= 2 && 2 <= agent.maxDifficulty) {
								result.agent = agent.noun;
								break;
							}
						}
						// The level as the client starts it, then its boss fight started by hand: the leader it spawns.
						Deploy(*run);
						Arrive(*run);
						Run(*run, 600);
						if (auto* encounters = game.GetEncounters()) {
							auto summary = encounters->Summarize();
							if (summary.bossMarker) {
								encounters->ActivateHordeSpawn(encounters->GetTriggerOf(summary.bossMarker));
								Run(*run, 200);
								summary = encounters->Summarize();
							}
							result.spawned = summary.bossLeader;
						}
						return result;
					};
					const auto on = play(std::nullopt, "campaign-map-room-1-2");
					const auto off = play(false, "campaign-map-room-1-2-off");
					const uint32_t zelems3 = utils::hash_id("zelems_3.Level");
					const uint32_t captain = utils::hash_id("ZelemSpecialOne_Captain.Noun");
					const uint32_t reinfect = utils::hash_id("vo_ship_flow_reinfect_zelems");
					const auto& vote = on.vote;
					const bool onGood = levelLoaded && on.loaded && vote.size() == 0x151 && At<uint32_t>(vote, 0x00) == zelems3 &&
						At<uint32_t>(vote, 0x04) == 2 && At<uint32_t>(vote, 0x08) == 0 && At<uint8_t>(vote, 0x10) == 0 && on.poolIsLevels &&
						At<uint32_t>(vote, 0x29) == captain && on.agent != 0 && At<uint32_t>(vote, 0x2D) == on.agent && At<uint32_t>(vote, 0x45) == 0 &&
						At<uint32_t>(vote, 0x49) == 0 && At<uint32_t>(vote, 0xE9) == zelems3 && on.spawned == captain &&
						RakNet::ChainVoteData::VoiceOverOf(2) == 0 && RakNet::ChainVoteData::VoiceOverOf(7) == reinfect;
					// Key off: today's bytes, the 1-1 constants and reinfect_zelems on 1-2's vote.
					const bool offAsBefore = off.loaded && off.vote.size() == 0x151 && At<uint32_t>(off.vote, 0x00) == zelems3 &&
						At<uint32_t>(off.vote, 0x04) == 2 && off.poolIsLevels &&
						At<uint32_t>(off.vote, 0x29) == utils::hash_id("ZelemSpecialHaster_Captain.Noun") &&
						At<uint32_t>(off.vote, 0x2D) == utils::hash_id("NomadSpacetimeAgent.Noun") && At<uint32_t>(off.vote, 0x45) == reinfect;
					Report("campaign-map-room-1-2-pre-run-vote-is-1-2s", onGood && offAsBefore,
						std::format("on: bytes={} level={:#x} index={} won={} pool={}:{} leader={} agent={} vo={:#x} cap={} last={:#x} spawned={} | "
							"off: level={:#x} index={} leader={} agent={} vo={:#x} spawned={}", vote.size(), At<uint32_t>(vote, 0x00),
							At<uint32_t>(vote, 0x04), At<uint8_t>(vote, 0x10), on.pool, on.poolIsLevels, NounName(At<uint32_t>(vote, 0x29)),
							NounName(At<uint32_t>(vote, 0x2D)), At<uint32_t>(vote, 0x45), At<uint32_t>(vote, 0x49), At<uint32_t>(vote, 0xE9),
							NounName(on.spawned), At<uint32_t>(off.vote, 0x00), At<uint32_t>(off.vote, 0x04), NounName(At<uint32_t>(off.vote, 0x29)),
							NounName(At<uint32_t>(off.vote, 0x2D)), At<uint32_t>(off.vote, 0x45), NounName(off.spawned)));
				}

				// PRE_RUN_VOTE_FROM_LEVEL leaves 1-1's vote before a run as it was, but for its VO: every offset base4's
				// writer fills is the same with the key on and off (the pool is each game's own draw, so it is checked
				// against its chain data), except 0x45, which is 0 (1-1's entry has no VO; reinfect_zelems is 2-3's).
				void CheckFirstLevelPreRunVoteAsBefore() {
					Instance::CampaignKeys keys;
					keys.chainContinue = false;
					auto onRun = StartLevel(1, keys, "campaign-1-1-vote-on", false, 0);
					const auto on = AskForPreRunVote(*onRun);
					keys.preRunVoteFromLevel = false;
					auto offRun = StartLevel(1, keys, "campaign-1-1-vote-off", false, 0);
					const auto off = AskForPreRunVote(*offRun);

					const uint32_t zelems1 = utils::hash_id("zelems_1.Level");
					const uint32_t fmv2 = utils::hash_id("fmv_02_zelems.vp6");
					const uint32_t fmv3 = utils::hash_id("fmv_03_nocturna.vp6");
					const auto base4 = [&](const std::vector<uint8_t>& vote, uint32_t voiceOver, const CampaignGame& run) {
						bool good = vote.size() == 0x151 && At<uint32_t>(vote, 0x00) == zelems1 && At<uint32_t>(vote, 0x04) == 1 &&
							At<uint32_t>(vote, 0x08) == 0 && At<float>(vote, 0x0C) == 1800000.f && At<uint8_t>(vote, 0x10) == 0 &&
							At<uint32_t>(vote, 0x29) == utils::hash_id("ZelemSpecialHaster_Captain.Noun") &&
							At<uint32_t>(vote, 0x2D) == utils::hash_id("NomadSpacetimeAgent.Noun") && At<uint32_t>(vote, 0x39) == 0 &&
							At<uint32_t>(vote, 0x3D) == fmv2 && At<uint32_t>(vote, 0x41) == fmv2 && At<uint32_t>(vote, 0x45) == voiceOver &&
							At<uint32_t>(vote, 0x49) == 0 && At<uint32_t>(vote, 0xD9) == 0 && At<uint32_t>(vote, 0xDD) == fmv3 &&
							At<uint32_t>(vote, 0xE1) == fmv3 && At<uint32_t>(vote, 0xE9) == zelems1;
						for (uint32_t i = 0; good && i < 6; ++i) {
							good = At<uint32_t>(vote, 0x11 + 4 * i) == run.game->GetChainData().GetEnemyNoun(i) &&
								At<uint32_t>(vote, 0xED + 4 * i) == 10 * (i + 1);
						}
						return good;
					};
					const bool onGood = base4(on, 0, *onRun);
					const bool offGood = base4(off, utils::hash_id("vo_ship_flow_reinfect_zelems"), *offRun);
					Report("campaign-1-1-pre-run-vote-as-before-but-its-vo", onGood && offGood,
						std::format("on={} (vo={:#x}) off={} (vo={:#x}) leader={} agent={}", onGood, At<uint32_t>(on, 0x45), offGood, At<uint32_t>(off, 0x45),
							NounName(At<uint32_t>(on, 0x29)), NounName(At<uint32_t>(on, 0x2D))));
				}

				// 1-3 and 2-1 start their boss arena from a tutorial job (no DirectorTrigger_SpawnBoss): the job
				// must get through its nPlayer calls to its last nGameDirector.ActivateHordeSpawn, or those
				// levels cannot end. Run as the boss arena's trigger runs it, for an unbeaten player.
				void CheckTutorialJobStartsItsHorde(uint32_t index, const char* module, const char* name) {
					auto run = StartLevel(index, ContinueOn(), std::format("campaign-tutorial-{}", index), false);
					auto& game = *run->game;
					Deploy(*run);
					Arrive(*run);
					Run(*run, 200);
					auto* encounters = game.GetEncounters();
					const auto summary = encounters ? encounters->Summarize() : LevelEncounters::Summary {};
					const auto player = run->Player();
					const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
					const size_t traceFrom = run->trace->size();
					const auto calledAt = utils::get_milliseconds();
					bool called = false;
					std::string error;
					if (encounters && hero && summary.bossMarker) {
						sol::state_view state(game.GetLua().GetState());
						sol::protected_function main = state[module]["main"];
						const sol::protected_function_result result = main(encounters->GetTriggerOf(summary.bossMarker), hero->GetId());
						called = result.valid();
						if (!called) {
							const sol::error failure = result;
							error = failure.what();
						}
					}
					int64_t activatedAt = -1;
					for (int waited = 0; waited < 40000 && activatedAt < 0; waited += 100) {
						Run(*run, 100);
						if (Count(*run, "ACTIVATEHORDESPAWN", traceFrom) > 0) {
							activatedAt = static_cast<int64_t>(utils::get_milliseconds() - calledAt);
						}
					}
					const auto after = encounters ? encounters->Summarize() : LevelEncounters::Summary {};
					const size_t unlockTraces = Count(*run, "CRYSTALS", traceFrom) + Count(*run, "OVERDRIVE", traceFrom);
					const bool positive = Count(*run, "SPAWN object=") > 0;
					std::ifstream gaps { std::string(gapPath) };
					size_t gapsSeen = 0;
					for (std::string line; std::getline(gaps, line);) {
						if (line.find("UnlockCrystals") != std::string::npos || line.find("DropCrystals") != std::string::npos ||
							line.find("UnlockOverdrive") != std::string::npos) {
							++gapsSeen;
						}
					}
					Report(name, called && activatedAt >= 0 && after.bossStarted && unlockTraces > 0 && positive,
						std::format("level={} called={} activatedAfterMs={} bossStarted={} unlockTraces={} levelTraced={} gapLines={} error={}",
							ChainLevels::Game().LevelName(index), called, activatedAt, after.bossStarted, unlockTraces, positive, gapsSeen,
							error.substr(0, 120)));
				}

				static constexpr const char* tracePath = "script-campaign-trace.txt";
				static constexpr const char* gapPath = "script-campaign-missing.txt";

				std::ostream& mReport;
		};
	}

	void CampaignCheck::Run(std::ostream& report, std::string_view suite) {
		std::filesystem::remove("script-campaign-trace.txt");
		std::filesystem::remove("script-campaign-missing.txt");
		Campaign campaign(report);
		if (suite == "levels") {
			campaign.RunLevels();
			return;
		}
		campaign.RunShort();
	}
}
