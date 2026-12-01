// Include
#include "instance.h"

#include "campaignrun.h"
#include "chainvote.h"
#include "chainlevels.h"
#include "config.h"
#include "leveltriggers.h"
#include "lua.h"
#include "markersetroll.h"
#include "noun.h"
#include "preparedlevel.h"
#include "objectmanager.h"

#include "raknet/server.h"

#include "sporenet/user.h"
#include "utils/functions.h"

#include <algorithm>
#include <format>
#include <iostream>
#include <map>

// Instance's part in the campaign (docs/campaign.md): a chain level prepared before its vote and
// committed at its start. The rules are in ChainLevels, CampaignRun and ChainVoteFields.

// Game
namespace Game {
	// The next level's director stream and the leader's stream: a Phylum choice (INFERRED: how the original
	// seeded them is not known), stable for a given game seed and index.
	uint32_t NextLevelSeed(uint32_t directorSeed, uint32_t index) {
		return utils::hash_id(std::format("director:{}:{}", directorSeed, index));
	}

	uint32_t LeaderSeed(uint32_t directorSeed, uint32_t index) {
		return utils::hash_id(std::format("leader:{}:{}", directorSeed, index));
	}

	std::vector<uint32_t> Instance::GetPlayerProgressions() const {
		std::vector<uint32_t> progressions;
		for (const auto& [_, player] : mPlayers) {
			if (player) {
				progressions.push_back(player->GetChainProgression());
			}
		}
		return progressions;
	}

	bool Instance::IsFirstVisit(uint32_t index) const {
		// With no player in the game yet (Blaze CreateGame loads the level before anyone joins) it is a
		// first visit, as Phylum always took it then (INFERRED, a Phylum choice).
		const auto progressions = GetPlayerProgressions();
		return progressions.empty() || CampaignRun::IsFirstVisit(index, progressions);
	}

	std::optional<PreparedLevel> Instance::PrepareLevel(uint32_t index, bool firstVisit, DirectorRandom& stream, uint32_t streamSeed) const {
		const auto start = utils::get_milliseconds();
		const auto* entry = ChainLevels::Game().Find(index);
		if (!entry) {
			std::cout << "Campaign: no chain level " << index << std::endl;
			return std::nullopt;
		}

		PreparedLevel prepared;
		prepared.index = index;
		prepared.name = entry->level;
		prepared.firstVisit = firstVisit;
		if (!prepared.level.Load(std::format("{}-{}", ChainLevels::World(index), ChainLevels::Stage(index)), prepared.name)) {
			return std::nullopt;
		}
		prepared.navMesh = prepared.level.GetNavMesh();

		// HORDE_EVERY_LEVEL: the first of the level's variant seeds whose roll draws a horde trigger, so the
		// client loads that horde's scenery and the server (ChooseMarkersets, from the same seed) its doors,
		// gates and waves. With the first seed 11 of the 23 levels after 1-1 drew their empty horde variant on
		// every run. 1-1's first seed already draws Ai_Horde_1, so 1-1 is as before.
		if (Config::GetBool(ConfigKey::CONFIG_HORDE_EVERY_LEVEL)) {
			std::vector<VariantEntry> entries;
			for (const auto& markersetEntry : prepared.level.GetMarkersetEntries()) {
				entries.push_back({ markersetEntry.name, markersetEntry.group, markersetEntry.weight, {} });
			}
			std::map<std::string, bool> known;
			const auto hasHorde = [&prepared, &known](const std::string& name) {
				const auto [it, fresh] = known.try_emplace(name, false);
				if (fresh) {
					Markerset markerset;
					it->second = prepared.level.GetMarkerset(name, markerset) && std::ranges::any_of(markerset.GetMarkers(), [](const MarkerPtr& marker) {
						return IsEncounterMarker(*marker) && ClassifySpawnMarker(marker->GetNoun()) == DirectorSpawnKind::HordeTrigger;
					});
				}
				return it->second;
			};
			if (const auto pick = PickHordeSeed(entries, prepared.name, hasHorde)) {
				prepared.markersetSeed = pick->seed;
				prepared.markersetAttempt = pick->attempt;
				prepared.hordeMarkerset = pick->horde;
			}
			std::cout << "Director: variant seed " << (prepared.markersetSeed ? prepared.markersetSeed : LevelVariantSeed(prepared.name, 1))
				<< " (attempt " << (prepared.markersetAttempt ? prepared.markersetAttempt : 1) << ") for " << prepared.name << ", horde "
				<< (prepared.hordeMarkerset.empty() ? "none" : prepared.hordeMarkerset) << std::endl;
		}

		// The level's enemy types, as the client's director picks them (0x9fc445): on a first visit
		// the firstTimeConfig entries for this difficulty, falling back to levelConfig when that has
		// no minions. The client's repeat visit also mixes in the planet and element configs
		// (0x9fc150); that is not built, so a repeat visit uses levelConfig alone (approximate).
		// The draws are LoadLevel's of before, in the same order, on the stream given.
		prepared.difficulty = std::max<uint32_t>(index, 1);
		const auto chooseFrom = [this, &prepared, &stream](const LevelConfig& config) {
			return ChooseLevelPool(GetDirectorEntries(config.GetMinions()), GetDirectorEntries(config.GetSpecials()),
				prepared.difficulty, stream);
		};
		DirectorSection levelPool = chooseFrom(firstVisit ? prepared.level.GetFirstTimeConfig() : prepared.level.GetConfig());
		if (levelPool.minions.empty() && firstVisit) {
			levelPool = chooseFrom(prepared.level.GetConfig());
		}
		prepared.pool = AllocateSections(levelPool, DefaultSectionBuckets(), prepared.difficulty, stream);

		// The six enemies the client preloads (ChainVoteMsgs). A slot with no enemy stays 0: the
		// hash of an empty name is no noun, and the client's preload does not check for one.
		const auto& nounDatabase = NounDatabase::Instance();
		std::cout << "Director: seed " << streamSeed << ", difficulty " << prepared.difficulty << ", enemies";
		for (uint32_t i = 0; i < directorLevelPoolSize; ++i) {
			const uint32_t minion = i < levelPool.minions.size() ? levelPool.minions[i].noun : 0;
			const uint32_t special = i < levelPool.specials.size() ? levelPool.specials[i].noun : 0;
			prepared.nouns[i] = minion;
			prepared.nouns[i + directorLevelPoolSize] = special;
			for (const uint32_t id : { minion, special }) {
				if (const auto noun = id ? nounDatabase.Get(id) : nullptr) {
					std::cout << " " << noun->GetName();
				}
			}
		}
		std::cout << std::endl;

		// The final fight's leader, in LevelEncounters' order (the level's own kind, else the other), on a
		// stream of its own so the pool's stream is not touched. The encounter later spawns this one.
		DefaultDirectorRandom leaderStream(LeaderSeed(mDirectorRandom.GetSeed(), index));
		const auto levelBosses = GetDirectorEntries(prepared.level.GetConfig().GetBosses());
		const auto planetBosses = GetDirectorEntries(prepared.level.GetPlanetConfig().GetBosses());
		const auto captains = GetDirectorEntries(prepared.level.GetConfig().GetCaptains());
		const bool bossLevel = IsBossDifficulty(prepared.difficulty);
		const auto pickBoss = [&] { return PickBoss(levelBosses, planetBosses, prepared.difficulty, leaderStream); };
		const auto pickCaptain = [&] { return PickCaptain(captains, prepared.difficulty, leaderStream); };
		prepared.leader = bossLevel ? pickBoss() : pickCaptain();
		if (prepared.leader == 0) {
			prepared.leader = bossLevel ? pickCaptain() : pickBoss();
		}

		// The planet's agent: the first of the planet config's agents for this difficulty (INFERRED that
		// the vote's second preload is it; 1-1's has always been NomadSpacetimeAgent, the Zelem planet's).
		for (const auto& agent : GetDirectorEntries(prepared.level.GetPlanetConfig().GetAgents())) {
			if (agent.minDifficulty <= prepared.difficulty && prepared.difficulty <= agent.maxDifficulty) {
				prepared.agent = agent.noun;
				break;
			}
		}

		const auto collectSpawns = [&prepared](const std::string& markersetName) {
			Markerset markerset;
			if (prepared.level.GetMarkerset(markersetName, markerset)) {
				for (const auto& marker : markerset.GetMarkersByType(utils::hash_id("CameraSpawnPoint.Noun"))) {
					prepared.spawnPoints.push_back(marker->GetPosition());
				}
			}
		};
		collectSpawns(prepared.name + "_design.Markerset");
		if (prepared.spawnPoints.empty()) {
			collectSpawns(prepared.name + "_design_spawners.Markerset");
		}

		prepared.prepareMs = utils::get_milliseconds() - start;
		return prepared;
	}

	void Instance::CommitLevel(PreparedLevel&& prepared) {
		mLevel = std::move(prepared.level);
		mNavMesh = prepared.navMesh;
		mPlayerSpawnpoints = std::move(prepared.spawnPoints);
		mDirectorPool = std::move(prepared.pool);
		mDirectorDifficulty = prepared.difficulty;
		mPreparedLeader = prepared.leader;
		if (prepared.stream) {
			// A next level's draws go on from its own stream (mOrbRandom points at the member, so it follows).
			mDirectorRandom = *prepared.stream;
		}

		mChainData.SetLevelByIndex(prepared.index);
		mChainData.SetMarkersetSeed(prepared.index, prepared.markersetSeed);
		for (uint32_t i = 0; i < prepared.nouns.size(); ++i) {
			mChainData.SetEnemyNounId(prepared.nouns[i], i);
		}
		// The vote's preload of the leader and agent, from the data with CHAIN_CONTINUE or
		// PRE_RUN_VOTE_FROM_LEVEL on (for 1-1 the same nouns as the constants); with both off the vote keeps
		// the 1-1 constants it always had, whatever the level.
		if (UsesPreparedLeader()) {
			mChainData.SetLevelNounId(prepared.leader, 0);
			mChainData.SetLevelNounId(prepared.agent, 1);
		}
		mLevelLoaded = true;
	}

	bool Instance::LoadLevel() {
		if (mLevelLoaded) {
			return true;
		}

		const uint32_t index = mChainData.GetLevelIndex();
		// With CHAIN_CONTINUE off, base4's rule (first visit while the chain data is not completed). The
		// two agree whenever the level is loaded before anyone joins, which is how Blaze loads it.
		const bool firstVisit = ChainContinueOn() ? IsFirstVisit(index) : !mChainData.IsCompleted();
		auto prepared = PrepareLevel(index, firstVisit, mDirectorRandom, mDirectorRandom.GetSeed());
		if (!prepared) {
			return false;
		}
		CommitLevel(std::move(*prepared));
		return true;
	}

	void Instance::PrepareNextLevel() {
		mNextLevel.reset();
		mChainData.ClearNextLevel();
		if (!ChainContinueOn()) {
			return;
		}

		const uint32_t current = mChainData.GetLevelIndex();
		const auto next = CampaignRun::NextIndex(current);
		if (next) {
			const uint32_t seed = NextLevelSeed(mDirectorRandom.GetSeed(), *next);
			DefaultDirectorRandom stream(seed);
			std::cout << "Director: next seed " << seed << " for index " << *next << std::endl;
			if (auto prepared = PrepareLevel(*next, IsFirstVisit(*next), stream, seed)) {
				prepared->stream = stream;
				mNextLevel = std::move(*prepared);
			}
		}

		const bool allowed = CampaignRun::ContinueAllowed(current, next, mNextLevel.has_value(), ChainAcrossTiersOn());
		uint32_t fuelTanks = 0;
		for (const auto& [_, player] : mPlayers) {
			if (player && player->GetUser()) {
				fuelTanks = std::max(fuelTanks, player->GetUser()->get_account().unlockFuelTanks);
			}
		}
		const uint32_t cap = CampaignRun::ChainCap(allowed, ChainUnlimitedOn(), fuelTanks);
		if (mNextLevel) {
			mChainData.SetNextLevel(mNextLevel->index, utils::hash_id(mNextLevel->name + ".Level"), mNextLevel->nouns,
				{ mNextLevel->leader, mNextLevel->agent }, cap);
		}

		if (mLua) {
			const auto leader = mNextLevel ? NounDatabase::Instance().Get(mNextLevel->leader) : nullptr;
			mLua->Trace(std::format("LEVEL next prepared index={} name={} allowed={} cap={} leader={} prepare_ms={}",
				mNextLevel ? mNextLevel->index : 0, mNextLevel ? mNextLevel->name : "-", allowed, cap,
				leader ? leader->GetName() : "-", mNextLevel ? mNextLevel->prepareMs : 0));
		}
	}
}

namespace Game {
	bool Instance::CanContinue() const {
		const auto cap = mChainData.GetChainCap();
		return ChainContinueOn() && mNextLevel.has_value() && mLevelEnd.GetOutcome() == LevelOutcome::Completed &&
			mChainData.IsCompleted() && cap != 0 && !ClientForcesCashOut(cap, mChainData.GetProgression());
	}

	void Instance::ReleaseLevelObjects() {
		mObjects.clear();
		mPendingCreates.clear();
		mCorpses.clear();
		mHeldMoves.clear();
		mKillCredit = KillCredit {};
		mCollisionAtDeath.clear();
		mCastPursuit = CastPursuit {};
		mRecentDamage = RecentDamage {};
		mDirectorWave.clear();
		mOrbExpiry.clear();
		mOrbOccupancy.clear();
		mMarkers.clear();
		for (const auto& [_, player] : mPlayers) {
			if (player) {
				player->EndLevel();
			}
		}
	}

	void Instance::ResetLevelValues() {
		mPlayerSpawnpoints.clear();
		mDirectorSpawner = DirectorSpawner {};
		mChosenMarkersets.clear();
		mClientDrawnMarkersets.reset();
		mDirectorDifficulty = 1;
		mDirectorBuilt = false;
		mDirectorTime = 0;
		mDirectorPool = {};
		mPreparedLeader = 0;
		mLevelClock = LevelClock {};
		mLevelEnd = LevelEnd {};
		mBoss = BossState {};
		mKillTally = KillTally {};
		mObjectivesStarted = false;
		mLevelExitCreated = false;
		mResurrectOrbs = ResurrectOrbGate {};
		mOrbFullMs.clear();
		mResurrectOrbFullMs = 0;
		mDeadHeroSince.clear();
		mVotePingAtMs = 0;
		mReturnToShip = ReturnToShip {};
		// INFERRED: the results and the cash-out block are rebuilt per level (the cash-out after a chain
		// shows the last level's kills and damage; planetsCompleted counts the run). With LOOT_REWARDS on,
		// the medals, DNA, XP and items come from the chain's RewardLedger, which is not reset here
		// (docs/loot.md). Whether the original summed the run is not known (PLAN stage 5).
		mLevelResults = {};
		mCashOutData = {};
		// LOOT_DROPS: level 1's DNA objects and item containers went with its objects. The chain's
		// RewardLedger stays: the rewards move only at the Cash Out (docs/loot.md).
		mDnaDrops.clear();
		mItemDrops.clear();
		mCashOutFallback.clear();
		mTeleportersCreated = false;
		mObelisksCreated = false;
		mGameStarted = false;
		mLevelLoaded = false;
		mScriptsReady = false;
		mNavMesh.reset();
		mLevel = Level {};
		// Keyed by object id; ids are never reused, so this only frees level 1's entries.
		mAnimationTrace = AnimationTrace {};
	}

	bool Instance::BeginNextLevel() {
		if (!mServer || !CanContinue()) {
			if (mLua) {
				mLua->Trace(std::format("LEVEL next refused server={} canContinue={}", mServer != nullptr, CanContinue()));
			}
			return false;
		}

		const auto start = utils::get_milliseconds();
		const uint32_t from = mChainData.GetLevelIndex();
		auto next = std::move(*mNextLevel);
		mNextLevel.reset();
		const auto prepareMs = next.prepareMs;

		// 1. Nothing of level 1 may run again: its scheduled tasks, its Lua events, its objects.
		CancelLevelTasks();
		// The client unloaded level 1 itself (0x4e6670) and is in the vote: nothing of the teardown goes.
		// The guard unmutes even if the teardown throws, so the server can never stay mute.
		size_t muted = 0;
		{
			struct Unmute {
				RakNet::Server& server;
				size_t& held;
				~Unmute() { held = server.SetMutedForLevelChange(false); }
			} unmute { *mServer, muted };
			mServer->SetMutedForLevelChange(true);
			mServer->EndLevel();
			ReleaseLevelObjects();
			TearDownLevelSystems();
		}
		ResetLevelValues();

		// 2. Level 2's world, its committed data, and the chain going on.
		CreateLevelSystems();
		CommitLevel(std::move(next));
		mChainData.SetCompleted(false);
		mChainData.ClearLevelResults();
		mChainData.ClearNextLevel();
		++mLevelCount;
		mReachedByContinue = true;
		// INFERRED: the abilities unlocked in a level are the level's (the next starts at its own
		// unlock count, ResetAbilityUnlocks), and the heroes the redeploy builds (PrepareGameStart ->
		// SetSquad) start at full health. The original's carry-over between chain levels is not known.
		for (const auto& [_, player] : mPlayers) {
			if (player) {
				player->ResetAbilityUnlocks();
				// The meter is kept through a chain (INFERRED); a running overdrive does not cross levels.
				player->EndOverdrive();
			}
		}

		mLua->Trace(std::format("LEVEL next from={} index={} name={} count={} won={} teardown_ms={} prepare_ms={} muted={}", from,
			mChainData.GetLevelIndex(), mChainData.GetName(), mLevelCount, mChainData.GetProgression(), utils::get_milliseconds() - start,
			prepareMs, muted));
		return true;
	}
}
