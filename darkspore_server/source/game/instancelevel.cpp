// Include
#include "instance.h"

#include "campaignrun.h"

#include "config.h"
#include "enginemodifier.h"
#include "herowalker.h"
#include "levelencounters.h"
#include "leveldestructibles.h"
#include "levelexit.h"
#include "levelobjectives.h"
#include "catalyst.h"
#include "lootdata.h"
#include "lootdrops.h"
#include "lootroll.h"
#include "lootrules.h"
#include "lua.h"
#include "object.h"
#include "objectmanager.h"
#include "serverevent.h"
#include "votetimer.h"
#include "navmesh.h"

#include "xpaward.h"
#include "xptable.h"
#include "difficultytuning.h"
#include "modifiersystem.h"
#include "modifiermanager.h"
#include "noun.h"

#include "raknet/server.h"
#include "sporenet/user.h"
#include "sporenet/part.h"
#include "sporenet/rewards.h"
#include "utils/functions.h"

#include <algorithm>
#include <array>
#include <optional>
#include <cmath>
#include <format>
#include <iostream>
#include <random>

// Instance's part in the level's objectives, clock and end, and in hero death and losing
// (docs/objectives.md). The rules are in ObjectiveSystem, LevelObjectives, LevelExit, LevelEnd,
// SquadState and KillTally; this ties them to the game's objects and players and to the network.

// Game
namespace Game {
	namespace {
		// The player's deployed hero, if it is alive and in the world.
		ObjectPtr LivingDeployedHero(const PlayerPtr& owner) {
			const auto hero = owner ? owner->GetDeployedCharacterObject() : nullptr;
			return hero && hero->GetHealth() > 0.f && !hero->IsInSquadReserve() ? hero : nullptr;
		}
	}

	void Instance::StartLevelObjectives() {
		if (mObjectivesStarted || !mLevelObjectives || !mScriptsReady || !Config::GetBool(ConfigKey::CONFIG_LEVEL_OBJECTIVES)) {
			return;
		}
		mObjectivesStarted = true;

		// Which objectives a level got was the original server's choice, and it is lost (INFERRED,
		// ChooseLevelObjectives). An objective is left out when the level cannot run it yet.
		auto& system = mLevelObjectives->GetSystem();
		const auto interactables = [this](std::string_view ability) {
			size_t count = 0;
			for (const auto& object : mObjectManager->GetActiveObjects()) {
				const auto& interactable = object->GetInteractableData();
				if (interactable && interactable->GetAbility() == utils::hash_id(ability)) {
					++count;
				}
			}
			return count;
		};
		const auto skipReason = [&](const std::string& name) -> std::optional<std::string> {
			if (!system.FindByName(name)) {
				return "no script registers it";
			}
			if (utils::string_iequals(name, "DestroyAllDestructables")) {
				// Its ObjectiveStatus divides by GetRegisteredDestructibles, which stays 0 until the
				// destructibles can be destroyed: LEVEL_DESTRUCTIBLES only places them (docs/level-objects.md).
				// destructibles can be destroyed (LEVEL_BREAKABLES), and a level may have none.
				if (!Config::GetBool(ConfigKey::CONFIG_LEVEL_DESTRUCTIBLES)) {
					return "the server places no destructibles";
				}
				if (!Config::GetBool(ConfigKey::CONFIG_LEVEL_BREAKABLES)) {
					return "the destructibles cannot be destroyed (LEVEL_BREAKABLES is off; RegisteredDestructibles is 0)";
				}
				const size_t breakables = CountObjectiveDestructibles();
				if (breakables == 0) {
					return "the level has no breakable machines the objective counts";
				}
				return std::nullopt;
			}
			if (utils::string_iequals(name, "LootCrystals")) {
				return "quest crystals do not drop yet (nGameObject.DropObject)";
			}
			if (utils::string_iequals(name, "TouchAllObelisks") && interactables("InteractWithObelisk") == 0) {
				return "the level has no boss obelisks";
			}
			if (utils::string_iequals(name, "DontUseHealthObelisks") && interactables("InteractHealthObelisk") == 0) {
				return "the level has no health obelisks";
			}
			return std::nullopt;
		};

		const auto choice = ChooseLevelObjectives(mLevel.GetObjectiveNames(), skipReason);
		for (const auto& [name, reason] : choice.skipped) {
			std::cout << "Objective " << name << " left out: " << reason << std::endl;
		}
		StartObjectives(choice.chosen);
	}

	void Instance::StartObjectives(const std::vector<std::string>& names) {
		if (!mLevelObjectives || !Config::GetBool(ConfigKey::CONFIG_LEVEL_OBJECTIVES)) {
			return;
		}
		mObjectivesStarted = true;

		auto& system = mLevelObjectives->GetSystem();
		for (const auto& name : names) {
			const auto* definition = system.FindByName(name);
			const bool started = definition && mLevelObjectives->Start(definition->id);
			std::cout << "Objective " << name << (started ? " started" : " not started") << std::endl;
			if (started && mLua) {
				const auto record = system.GetRecord(definition->id);
				mLua->Trace(std::format("OBJECTIVE start objective={} name={} data={},{},{}", definition->id, name,
					record ? record->data[0][0] : 0, record ? record->data[0][1] : 0, record ? record->data[0][2] : 0));
			}
		}
	}

	std::vector<ObjectiveRecord> Instance::GetObjectiveRecords() const {
		if (!mLevelObjectives || !mObjectivesStarted || !Config::GetBool(ConfigKey::CONFIG_LEVEL_OBJECTIVES)) {
			return {};
		}
		return mLevelObjectives->GetSystem().GetRecords();
	}

	uint64_t Instance::GetObjectiveTimeMs() const {
		return mLevelClock.ElapsedMs(utils::get_milliseconds());
	}

	void Instance::StartLevelClock() {
		mLevelClock.Start(utils::get_milliseconds());
	}

	void Instance::SendObjectiveUpdate(const ObjectiveUpdate& update) {
		// Not once the level is won or lost. ObjectivesComplete (0x536ee0) left the medals in the same
		// record an update writes (0x536da0, through 0x518d00), whose state is always in progress, and
		// the vote's end-of-level panel reads that record later (0x43ed00): a death after the end would
		// take the medal off the vote screen.
		if (!mServer || mLevelEnd.IsOver() || !Config::GetBool(ConfigKey::CONFIG_LEVEL_OBJECTIVES)) {
			return;
		}
		if (mLua) {
			mLua->Trace(std::format("OBJECTIVE update objective={} player={} show={} voiceover={} data={},{},{}", update.id,
				update.player, update.show, update.voiceover, update.data[0], update.data[1], update.data[2]));
		}
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectiveUpdate(client, update);
		}
	}

	void Instance::SetBossId(uint32_t id) {
		mBoss.SetBossId(id);
		// The same field of DirectorState (mBossId, director+0x14), which the hordes' tracker sends.
		if (mEncounters) {
			mEncounters->GetDirectorState().SetBossId(id);
		}
	}

	void Instance::OnBossDefeated(uint32_t bossId) {
		if (mLua) {
			mLua->Trace(std::format("BOSS defeated object={}", bossId));
		}

		// A boss script can name another object the boss: Scaldron's second stage calls
		// nGameDirector.SetBossId once the first is down (modifier_scaldronboss_stage2death). While
		// that one lives, its own death ends the level (OnObjectDeath) instead of this fight's end
		// (INFERRED).
		const auto named = mBoss.GetBossId();
		if (named != 0 && named != bossId) {
			const auto object = mObjectManager ? mObjectManager->Get(named) : nullptr;
			if (object && !object->IsMarkedForDeletion() && object->GetHealth() > 0.f) {
				if (mLua) {
					mLua->Trace(std::format("BOSS waits for object={}", named));
				}
				return;
			}
		}

		// The fight's leader goes into the boss state only now: had it gone in at its spawn, its death
		// would have ended the level while its wave still fought.
		if (named == 0) {
			mBoss.SetBossId(bossId);
		}
		OnBossDead();
	}

	void Instance::OnBossDead() {
		if (!mBoss.MarkBossDead()) {
			return;
		}
		if (mLua) {
			mLua->Trace(std::format("BOSS dead object={}", mBoss.GetBossId()));
		}

		// mbBossComplete (director+0x10, mask bit 0x08): the client's music and UI variables follow it
		// (0x4e64d0); its RETURN TO SHIP button is ready 2 s later with mbBossHorde set, 11 s without,
		// when the boss-defeated voice plays (0x4e2740). Nothing in the client ends the level by itself:
		// that button is the way out (BeamOutAtLevelEnd), the exit's circle only with EXIT_CIRCLE on.
		// It goes out with the hordes' DirectorState on the next update (UpdateEncounters). With
		// LEVEL_END off too: that button is the only way to the old stand-in's vote (BeamOut).
		if (mEncounters) {
			mEncounters->GetDirectorState().SetBossComplete(true);
		}
	}

	void Instance::BeamOutAtLevelEnd(const PlayerPtr& player) {
		if (!player) {
			return;
		}

		const auto hero = LivingDeployedHero(player);
		const bool wasPending = mReturnToShip.IsPending(player->GetId());
		if (!mReturnToShip.Request(player->GetId(), mBoss.IsBossDead(), !mLevelEnd.IsOver(), hero != nullptr)) {
			// The client sends it once per level. A click while the hero is dead or in reserve is kept
			// and honoured once a living hero is deployed (UpdateReturnToShip, INFERRED).
			if (mLua && !wasPending) {
				mLua->Trace(std::format("BEAMOUT refused player={} bossDead={} over={} heroAlive={} pending={}", player->GetId(),
					mBoss.IsBossDead(), mLevelEnd.IsOver(), hero != nullptr, mReturnToShip.IsPending(player->GetId())));
			}
			return;
		}

		// What the exit's BeamOut does to each hero in its circle (ability_beamout.lua): BeamOutModifier
		// stops it, plays the beam-out and undeploys it after 0.5 s (UndeployPlayerObject).
		mHeroWalker->End(hero, "beamout");
		const uint32_t modifier = mLua ? RequestEngineModifier(*mLua, hero->GetId(), "BeamOutModifier") : 0;
		if (mLua) {
			mLua->Trace(std::format("BEAMOUT player={} object={} modifier={}{}", player->GetId(), hero->GetId(), modifier,
				wasPending ? " pending=1" : ""));
		}
		UpdateReturnToShip(utils::get_milliseconds());
	}

	void Instance::UpdateReturnToShip(uint64_t nowMs) {
		if (mLevelEnd.IsOver() || !mBoss.IsBossDead()) {
			return;
		}

		// A click kept from when the player had no living hero goes once one is deployed.
		for (const auto& [_, player] : mPlayers) {
			if (player && mReturnToShip.IsPending(player->GetId()) && LivingDeployedHero(player)) {
				BeamOutAtLevelEnd(player);
				if (mLevelEnd.IsOver()) {
					return;
				}
			}
		}

		// Checked again on each update, not only at a beam-out: a player still out there whose hero
		// dies, or who leaves, no longer holds the level open (as the circle waits only for living
		// heroes, INFERRED).
		if (!mReturnToShip.AnyBeamedOut()) {
			return;
		}
		uint32_t livingHeroes = 0;
		for (const auto& [_, other] : mPlayers) {
			if (other && LivingDeployedHero(other)) {
				livingHeroes |= ReturnToShip::Bit(other->GetId());
			}
		}
		mReturnToShip.Update(livingHeroes, nowMs);
	}

	bool Instance::ChainContinueOn() const {
		return mCampaignKeysForCheck.chainContinue.value_or(Config::GetBool(ConfigKey::CONFIG_CHAIN_CONTINUE));
	}

	bool Instance::ChainUnlimitedOn() const {
		return mCampaignKeysForCheck.unlimited.value_or(Config::GetBool(ConfigKey::CONFIG_CHAIN_UNLIMITED));
	}

	bool Instance::ChainAcrossTiersOn() const {
		return mCampaignKeysForCheck.acrossTiers.value_or(Config::GetBool(ConfigKey::CONFIG_CHAIN_ACROSS_TIERS));
	}

	bool Instance::ChainVoteTimeoutOn() const {
		return mCampaignKeysForCheck.voteTimeout.value_or(Config::GetBool(ConfigKey::CONFIG_CHAIN_VOTE_TIMEOUT));
	}

	float Instance::ChainVoteSeconds() const {
		if (mCampaignKeysForCheck.voteSeconds) {
			return static_cast<float>(*mCampaignKeysForCheck.voteSeconds);
		}
		// At least 10 s (a Phylum floor): a 0 or 1 in config.xml would cash the vote out before anyone
		// could choose. A value that is not a number gives the default.
		try {
			return static_cast<float>(ClampVoteSeconds(Config::GetU32(ConfigKey::CONFIG_CHAIN_VOTE_SECONDS)));
		} catch (const std::exception&) {
			return 150.f;
		}
	}

	bool Instance::ChainDeployTimeoutOn() const {
		return mCampaignKeysForCheck.deployTimeout.value_or(Config::GetBool(ConfigKey::CONFIG_CHAIN_DEPLOY_TIMEOUT));
	}

	float Instance::PreRunVoteSeconds() const {
		return static_cast<float>(mCampaignKeysForCheck.preRunSeconds.value_or(30));
	}

	bool Instance::SaveProgressionOn() const {
		return mCampaignKeysForCheck.saveProgression.value_or(Config::GetBool(ConfigKey::CONFIG_SAVE_PROGRESSION)) &&
			Config::GetBool(ConfigKey::CONFIG_SAVE_REWARDS) && Config::GetBool(ConfigKey::CONFIG_LOOT_REWARDS);
	}

	bool Instance::ProgressionAtLeaveOn() const {
		return SaveProgressionOn() &&
			mCampaignKeysForCheck.progressionAtLeave.value_or(Config::GetBool(ConfigKey::CONFIG_SAVE_PROGRESSION_AT_LEAVE));
	}

	bool Instance::PreRunVoteFromLevelOn() const {
		return mCampaignKeysForCheck.preRunVoteFromLevel.value_or(Config::GetBool(ConfigKey::CONFIG_PRE_RUN_VOTE_FROM_LEVEL));
	}

	void Instance::ResetLevelEnd() {
		mBoss = {};
		mLevelEnd = {};
		mVotePingAtMs = 0;
		mReturnToShip = {};
		if (mEncounters) {
			auto& state = mEncounters->GetDirectorState();
			state.SetBossComplete(false);
			state.SetBossId(0);
		}
	}

	void Instance::FillCashOutRewards() {
		// Its own generator: the cash-out also runs in --check-scripts, whose checks rely on the order of
		// utils::random's draws.
		std::mt19937 generator(static_cast<uint32_t>(utils::get_milliseconds()) ^ mData.id);
		const auto draw = [&generator](uint32_t low, uint32_t high) {
			return std::uniform_int_distribution<uint32_t>(low, high)(generator);
		};

		for (const auto& [_, player] : mPlayers) {
			const auto index = player ? player->GetId() : CashOutBlock::players;
			if (index >= CashOutBlock::players) {
				continue;
			}

			uint32_t level = 1;
			uint32_t xp = 0;
			if (const auto& user = player->GetUser()) {
				const auto& account = user->get_account();
				level = XpTable::NormaliseLevel(account.level);
				xp = XpTable::ClientXp(XpTable::NormaliseXp(account.level, account.xp));
			}

			// INFERRED placeholders (PLAN stage 5): no DNA or XP rule for a level was found in the game
			// data, so the DNA stays the old 50 and no XP is earned (before == after stops the XP bar at
			// once). Neither is credited to the account.
			mCashOutData.dna[index] = 50;
			mCashOutData.xpBefore[index] = xp;
			mCashOutData.xpAfter[index] = xp;

			// Four rolled items. A nonzero rigblock in slot 0 is also what makes the client count the
			// player as there (0x407ec9) and fill its XP bar. INFERRED: shown only; the parts are not
			// added to the inventory yet.
			for (auto& roll : mCashOutData.rolls[index]) {
				roll = MakeCashOutRoll(draw, level, mCashOutData.rarifiedChance64[index], mCashOutData.purifiedChance74[index]);
			}
		}

		// What each player's part of the block says, read back from the bytes that go out, so a play
		// test can check DNA, XP and the items from the trace (the rolls are time-seeded).
		if (mLua) {
			const auto bytes = mCashOutData.Bytes();
			for (const auto& [_, player] : mPlayers) {
				mLua->Trace(CashOutTrace(bytes, player ? player->GetId() : CashOutBlock::players));
			}
		}
	}

	int32_t Instance::CreditKillDna(const ObjectPtr& victim, uint32_t killerId) {
		const auto& noun = victim ? victim->GetNoun() : nullptr;
		const auto& npcClass = noun && (noun->IsCreature() || victim->IsBreakable()) ? noun->GetNonPlayerClassData() : nullptr;
		if (!npcClass) {
			return 0;
		}
		DnaVictim facts;
		facts.hero = victim->IsPlayerControlled();
		facts.pet = npcClass->IsPet();
		facts.playersTeam = victim->GetTeam() == 1;
		facts.dropTypes = npcClass->GetDropTypes();
		facts.cantDropLoot = !victim->CanDropLoot();
		if (!DnaDropEligible(facts)) {
			return 0;
		}

		// The player the kill counts for: the killer's (a pet's or a shot's owner, PlayerOf). INFERRED: with
		// nobody credited (an enemy's kill, a modifier with no owner), the only player of a single-player
		// game, since the DNA object would have dropped at the victim for whoever walked over it.
		uint8_t index = PlayerOf(killerId);
		if (index >= RewardLedger::players && mPlayers.size() == 1 && mPlayers.begin()->second) {
			index = mPlayers.begin()->second->GetId();
		}
		if (index >= RewardLedger::players) {
			return 0;
		}

		// What the drop is worth: the class's challengeValue, + 30 for an Elite (0x9ce140; INFERRED that
		// Elite.NPCAffix's EliteModifier running on the object is the client's affix test).
		int32_t value = npcClass->GetChallengeValue();
		const auto eliteAffix = NounDatabase::Instance().GetNpcAffix(utils::hash_id("Elite.NPCAffix"));
		if (eliteAffix && mModifiers && mModifiers->GetManager().FindFirst(victim->GetId(), utils::hash_id(eliteAffix->GetModifier()))) {
			value += eliteDropBonus;
		}

		// INFERRED: the DNADropped of the credited player's deployed hero (the killer's own for a hero kill,
		// the owner's for a pet's).
		float dnaDropped = 0.f;
		PlayerPtr credited;
		for (const auto& [_, player] : mPlayers) {
			if (player && player->GetId() == index) {
				credited = player;
			}
		}
		if (credited) {
			if (const auto hero = credited->GetDeployedCharacterObject()) {
				dnaDropped = hero->GetAttributeValue(AttributeType::DNADropped);
			}
		}

		const auto amount = DnaDropRule::Roll(std::max<uint32_t>(mDirectorDifficulty, 1), value, dnaDropped, *mLootRandom);
		if (!amount) {
			return 0;
		}
		// With no DNA objects in the level (LOOT_DROPS, a later stage), the DNA is collected at the kill.
		mRewardLedger.AddDna(index, *amount);
		if (mLua) {
			mLua->Trace(std::format("LOOT dna player={} victim={} value={} amount={} total={}", index, victim->GetId(), value, *amount,
				mRewardLedger.Dna(index)));
		}
		return *amount;
	}

	bool Instance::HandOverRewards(const PlayerPtr& player) {
		if (!player || !Config::GetBool(ConfigKey::CONFIG_LOOT_REWARDS)) {
			return false;
		}
		const auto index = player->GetId();
		if (mRewardLedger.HandedOver(index)) {
			if (mLua) {
				mLua->Trace(std::format("LOOT hand-over player={} skipped=already handed over", index));
			}
			return false;
		}
		const auto handOver = mRewardLedger.TakeHandOver(index);
		const auto& user = player->GetUser();
		// SAVE_PROGRESSION: the highest level the run won goes with the rewards, even when the chain earned
		// no DNA, XP or part; off, a grant never carries one and an empty hand-over still posts nothing.
		// INFERRED: raising it with the Cash Out (the client does not show whether the original raised it
		// at LevelComplete instead).
		const bool progressionOn = SaveProgressionOn();
		const uint32_t progression = progressionOn ? handOver.highestWon : 0;
		if (!user || (handOver.Empty() && progression == 0)) {
			return false;
		}

		// The parts the account gets: the records, level and rarity of each item; the rest INFERRED
		// (Part::FromLoot), the price from LootPreferences' itemCost.
		const auto data = LootTables::Get();
		SporeNet::RewardGrant grant;
		grant.dna = handOver.dna;
		grant.xpGain = handOver.xpGain;
		std::string items;
		for (const auto& item : handOver.items) {
			grant.parts.push_back(SporeNet::Part::FromLoot(item, utils::get_unix_time(),
				data->preferences.ItemCost(static_cast<uint32_t>(std::max(item.itemLevel, 1)))));
			items += std::format("{}{}:{}:{}:{}:{}:{}", items.empty() ? "" : ",", item.rigblock, item.suffix, item.prefix,
				item.prefixSecondary, item.itemLevel, item.rarity);
		}
		grant.chainProgression = progression;
		auto line = std::format("LOOT hand-over player={} dna={} xp={} parts={} items={}", index, grant.dna, grant.xpGain,
			grant.parts.size(), items);
		if (progressionOn) {
			line += std::format(" chain_progression={}", progression);
		}
		std::cout << line << std::endl;
		if (mLua) {
			mLua->Trace(line);
		}
		user->get_rewards().Post(std::move(grant));
		return true;
	}

	size_t Instance::KeepProgressionOfLostRun() {
		if (!SaveProgressionOn()) {
			return 0;
		}
		size_t posted = 0;
		for (const auto& [_, player] : mPlayers) {
			const auto& user = player ? player->GetUser() : nullptr;
			if (!user) {
				continue;
			}
			const auto index = player->GetId();
			const uint32_t won = mRewardLedger.HandedOver(index) ? 0 : mRewardLedger.HighestWon(index);
			if (won == 0) {
				continue;
			}
			// Only the progression: the run's DNA, XP and items are lost with it (tip 0x0b21ef7b).
			SporeNet::RewardGrant grant;
			grant.chainProgression = won;
			const auto line = std::format("LOOT progression kept after a loss player={} chain_progression={}", index, won);
			std::cout << line << std::endl;
			if (mLua) {
				mLua->Trace(line);
			}
			user->get_rewards().Post(std::move(grant));
			++posted;
		}
		return posted;
	}

	Instance::LeaveKeep Instance::ProgressionAtLeaveOf(const PlayerPtr& player) const {
		LeaveKeep keep;
		if (!player || !player->GetUser()) {
			return keep;
		}
		keep.user = player->GetUser();
		keep.index = player->GetId();
		// At the vote after a win (the level completed, no Continue yet) a Cash Out may still come, the
		// client's or the countdown's, and that hand-over carries the progression: nothing here then.
		if (!mRewardLedger.HandedOver(keep.index) && !mChainData.IsCompleted()) {
			keep.progression = mRewardLedger.HighestWon(keep.index);
		}
		return keep;
	}

	void Instance::RefreshProgressionAtLeave() {
		if (!ProgressionAtLeaveOn()) {
			return;
		}
		std::map<int64_t, LeaveKeep> now;
		for (const auto& [id, player] : mPlayers) {
			if (auto keep = ProgressionAtLeaveOf(player); keep.user) {
				now.emplace(id, std::move(keep));
			}
		}
		std::lock_guard<std::mutex> lock(mLeaveKeepMutex);
		mLeaveKeep.swap(now);
	}

	size_t Instance::KeepProgressionAtLeave(int64_t id) {
		if (!ProgressionAtLeaveOn()) {
			return 0;
		}
		const bool threaded = mServer && mServer->IsServing();
		LeaveKeep keep;
		if (threaded) {
			std::lock_guard<std::mutex> lock(mLeaveKeepMutex);
			if (const auto it = mLeaveKeep.find(id); it != mLeaveKeep.end()) {
				keep = it->second;
			}
		} else if (const auto it = mPlayers.find(id); it != mPlayers.end()) {
			// No game thread (an offline check, a server that never started): this thread is the game's.
			keep = ProgressionAtLeaveOf(it->second);
		}
		if (!keep.user || keep.progression == 0) {
			return 0;
		}
		{
			std::lock_guard<std::mutex> lock(mLeaveKeepMutex);
			auto& kept = mLeaveKept[id];
			if (kept >= keep.progression) {
				return 0;
			}
			kept = keep.progression;
		}
		// Only the progression: the run's DNA, XP and items are lost with it, as at a Game Over.
		SporeNet::RewardGrant grant;
		grant.chainProgression = keep.progression;
		const auto line = std::format("LOOT progression kept after a leave player={} chain_progression={}", keep.index, keep.progression);
		std::cout << line << std::endl;
		if (threaded) {
			// The Lua trace belongs to the game's thread.
			mServer->add_task([this, line] {
				if (mLua) {
					mLua->Trace(line);
				}
			});
		} else if (mLua) {
			mLua->Trace(line);
		}
		keep.user->get_rewards().Post(std::move(grant));
		return 1;
	}

	namespace {
		// The Catalyst a crystal noun of crystaltuning is (its type, rarity and prismatic flag name it).
		std::optional<Catalyst> CatalystForNoun(const std::string& noun) {
			const auto id = utils::hash_id(noun);
			for (uint32_t type = 0; type <= static_cast<uint32_t>(CatalystType::Thorns); ++type) {
				for (const auto rarity : { CatalystRarity::Common, CatalystRarity::Rare, CatalystRarity::Epic }) {
					for (const bool prismatic : { false, true }) {
						Catalyst catalyst(static_cast<CatalystType>(type), rarity, prismatic);
						if (catalyst.GetNounId() == id) {
							return catalyst;
						}
					}
				}
			}
			return std::nullopt;
		}
	}

	std::vector<ObjectPtr> Instance::DropDeathLoot(const ObjectPtr& victim, uint32_t killerId, uint32_t difficultyForCheck) {
		std::vector<ObjectPtr> made;
		const auto& noun = victim ? victim->GetNoun() : nullptr;
		// A creature's, or a broken machine's (dropType 16, DNA only; challengeValue 3).
		const auto& npcClass = noun && (noun->IsCreature() || victim->IsBreakable()) ? noun->GetNonPlayerClassData() : nullptr;
		if (!npcClass || victim->IsPlayerControlled() || npcClass->IsPet() || victim->GetTeam() == 1 || !mServer) {
			return made;
		}
		// Marked by nGameObject.MarkCantDropLoot: no drop at all (0x9ce8d0).
		if (!victim->CanDropLoot()) {
			if (mLua) {
				mLua->Trace(std::format("LOOT drop victim={} skipped=marked cant drop loot", victim->GetId()));
			}
			return made;
		}
		const auto data = LootTables::Get();
		const uint32_t difficulty = difficultyForCheck ? difficultyForCheck : std::max<uint32_t>(mDirectorDifficulty, 1);
		const uint32_t dropTypes = npcClass->GetDropTypes();

		// What the drop is worth: the class's challengeValue, + 30 for an Elite (properties 0x52356bef of
		// resource 0x3b01d7f6; INFERRED that the EliteModifier running is the client's affix test).
		int32_t value = npcClass->GetChallengeValue();
		const auto eliteAffix = NounDatabase::Instance().GetNpcAffix(utils::hash_id("Elite.NPCAffix"));
		if (eliteAffix && mModifiers && mModifiers->GetManager().FindFirst(victim->GetId(), utils::hash_id(eliteAffix->GetModifier()))) {
			value += eliteDropBonus;
		}
		// The killer's DNADropped and LootFind: its own for a hero, its owner's hero's for a pet or a shot.
		float dnaDropped = 0.f;
		float lootFind = 0.f;
		float crystalFind = 0.f;
		const auto killerPlayer = PlayerOf(killerId);
		for (const auto& [_, player] : mPlayers) {
			if (player && player->GetId() == killerPlayer) {
				if (const auto hero = player->GetDeployedCharacterObject()) {
					dnaDropped = hero->GetAttributeValue(AttributeType::DNADropped);
					lootFind = hero->GetAttributeValue(AttributeType::LootFind);
					crystalFind = hero->GetAttributeValue(AttributeType::CrystalFind);
				}
			}
		}

		// Where: the navmesh point nearest the victim (0x9e8d50). APPROXIMATE: put where it lands, without
		// the client's lob (2.5 m over 0.5 s, 0xa2ef00).
		glm::vec3 dropPoint = victim->GetPosition();
		if (mNavMesh && mNavMesh->IsLoaded()) {
			if (const auto point = mNavMesh->Project(dropPoint, mNavMesh->LayerForPoint(), NavMesh::defaultProjectDistance)) {
				dropPoint = *point;
			}
		}
		const auto place = [&](const ObjectPtr& object, float offset) {
			object->SetPosition(dropPoint + glm::vec3(offset, 0.f, 0.f));
			SendObjectCreate(object);
			for (const auto& [_, client] : mServer->GetClients()) {
				if (const auto& lootData = object->GetLootData()) {
					mServer->SendLootDataUpdate(client, object, *lootData);
				}
				if (const auto& interactable = object->GetInteractableData()) {
					mServer->SendInteractableDataUpdate(client, object, *interactable);
				}
			}
			made.push_back(object);
		};

		// Crystals (bit 4), 0xa18600 per round: from difficulty 4, a crystaltuning noun by level, dropped with
		// its catalyst's LootData and picked up by the server's own crystal pickup (PickupCatalyst).
		// INFERRED: the crystal level itself is not sent (LootData's catalyst level is the rarity, as the
		// pickup reads it back); who gets a crystal in multiplayer is not settled.
		constexpr uint32_t crystalBit = 1u << 2;
		if (dropTypes & crystalBit) {
			const auto players = static_cast<uint32_t>(std::max<size_t>(mPlayers.size(), 1));
			const auto rounds = CrystalDropRule::Rounds(static_cast<uint32_t>(npcClass->GetType()), players, *mLootRandom);
			for (uint32_t round = 0; round < rounds; ++round) {
				if (!CrystalDropRule::Passes(difficulty, value, crystalFind, *mLootRandom)) {
					continue;
				}
				const auto level = data->crystals.RollLevel(difficulty, *mLootRandom);
				const auto* crystal = data->crystals.RollCrystal(level, *mLootRandom);
				const auto catalyst = crystal ? CatalystForNoun(crystal->noun) : std::nullopt;
				if (!catalyst) {
					continue;
				}
				auto object = mObjectManager->Create(catalyst->GetNounId());
				if (!object) {
					continue;
				}
				const auto& lootData = object->CreateLootData();
				lootData->SetId(mNextLootDropId++);
				lootData->SetCatalyst(*catalyst);
				const auto& interactable = object->CreateInteractableData();
				interactable->SetUsesAllowed(1);
				interactable->SetTimesUsed(0);
				interactable->SetAbility(utils::hash_id("PickUpLoot"));
				place(object, -1.f - static_cast<float>(round));
				if (mLua) {
					mLua->Trace(std::format("LOOT drop crystal object={} victim={} noun={} level={}", object->GetId(), victim->GetId(), crystal->noun, level));
				}
			}
		}

		// DNA (bit 16): one object with the rule's amount, for whoever walks over it.
		constexpr uint32_t dnaBit = 1u << 4;
		if (dropTypes & dnaBit) {
			if (const auto amount = DnaDropRule::Roll(difficulty, value, dnaDropped, *mLootRandom)) {
				if (auto object = mObjectManager->Create(utils::hash_id("DNA.Noun"))) {
					const auto& lootData = object->CreateLootData();
					lootData->SetId(mNextLootDropId++);
					lootData->SetDNAAmount(static_cast<float>(*amount));
					mDnaDrops[object->GetId()] = *amount;
					place(object, 0.f);
					if (mLua) {
						mLua->Trace(std::format("LOOT drop dna object={} victim={} value={} amount={}", object->GetId(), victim->GetId(), value, *amount));
					}
				}
			}
		}

		// Loot (bit 8): the death drop rule's draws, each an in-level item in a container by its rarity.
		// INFERRED: the client's gate (config flag 0x33184138) is on; an empty roll drops nothing.
		constexpr uint32_t lootBit = 1u << 3;
		if ((dropTypes & lootBit) && data->Usable()) {
			const auto players = static_cast<uint32_t>(std::max<size_t>(mPlayers.size(), 1));
			const auto drops = DeathDropRule::LootDrops(static_cast<uint32_t>(npcClass->GetType()), players, value, lootFind, *mLootRandom);
			for (uint32_t i = 0; i < drops; ++i) {
				const auto item = RollInLevelItem(difficulty, data->preferences, data->catalog, *mLootRandom);
				const char* nounName = item ? LootNounForRarity(item->rarity) : nullptr;
				if (!nounName) {
					continue;
				}
				auto object = mObjectManager->Create(utils::hash_id(nounName));
				if (!object) {
					continue;
				}
				const auto roll = CashOutRoll::FromLootItem(*item);
				const auto& lootData = object->CreateLootData();
				const auto id = mNextLootDropId++;
				lootData->SetId(id);
				lootData->SetInstanceId(0); // shared by every player (0x9cdf40)
				lootData->SetItem(roll.rigblock, roll.suffix, roll.prefix, roll.prefixSecondary, item->itemLevel, static_cast<int32_t>(item->rarity));
				const auto& interactable = object->CreateInteractableData();
				interactable->SetUsesAllowed(1);
				interactable->SetTimesUsed(0);
				interactable->SetAbility(utils::hash_id("PickUpLoot"));
				mItemDrops[object->GetId()] = *item;
				place(object, 1.f + static_cast<float>(i));
				if (mLua) {
					mLua->Trace(std::format("LOOT drop item object={} victim={} noun={} rigblock={} suffix={} prefix={} level={} rarity={}",
						object->GetId(), victim->GetId(), nounName, item->rigblock, item->suffix, item->prefix, item->itemLevel, item->rarity));
				}
			}
		}
		return made;
	}

	void Instance::OnGravityForceChanged(uint32_t objectId) {
		mGravitySources.insert(objectId);
		if (mLua) {
			if (const auto object = mObjectManager->Get(objectId)) {
				const auto& gravity = object->GetGravityForce();
				mLua->Trace(std::format("GRAVITY force object={} radius={:.2f} force={:.2f} forceForMover={:.2f}", objectId, gravity.radius,
					gravity.force, gravity.forceForMover));
			}
		}
	}

	void Instance::UpdateGravityPulls() {
		if (mGravitySources.empty() && mGravityPulled.empty()) {
			return;
		}
		const bool on = Config::GetBool(ConfigKey::CONFIG_GRAVITY_PULL);
		// The sources that still pull.
		std::vector<ObjectPtr> sources;
		for (auto it = mGravitySources.begin(); it != mGravitySources.end();) {
			const auto source = mObjectManager->Get(*it);
			if (!source || source->IsMarkedForDeletion()) {
				it = mGravitySources.erase(it);
				continue;
			}
			const auto& gravity = source->GetGravityForce();
			if (on && gravity.radius > 0.f && gravity.forceForMover != 0.f) {
				sources.push_back(source);
			}
			++it;
		}

		std::map<uint32_t, glm::vec3> wanted;
		for (const auto& [_, player] : mPlayers) {
			const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
			if (!hero || hero->GetHealth() <= 0 || hero->IsMarkedForDeletion() || !hero->HasLocomotionData()) {
				continue;
			}
			glm::vec3 velocity {};
			for (const auto& source : sources) {
				if (source->GetTeam() == hero->GetTeam()) {
					continue;
				}
				const auto& gravity = source->GetGravityForce();
				// Across the ground only: an orb that floats does not lift a hero.
				glm::vec3 toSource = source->GetPosition() - hero->GetPosition();
				toSource.z = 0.f;
				const float distance = glm::length(toSource);
				// At the centre there is no direction to go.
				if (distance > gravity.radius || distance < 0.05f) {
					continue;
				}
				// A negative number pulls in, a positive one pushes out.
				velocity += toSource / distance * -gravity.forceForMover;
			}
			if (velocity != glm::vec3 {}) {
				wanted[hero->GetId()] = velocity;
			}
		}

		// Out of every radius: let go.
		for (auto it = mGravityPulled.begin(); it != mGravityPulled.end();) {
			if (wanted.contains(it->first)) {
				++it;
				continue;
			}
			// Only a hero still moved by the pull is stopped: one that walked off by itself, died or was
			// swapped out keeps what it has.
			if (const auto hero = mObjectManager->Get(it->first); hero && hero->HasLocomotionData() && hero->GetHealth() > 0 &&
				!hero->IsInSquadReserve() && (hero->GetLocomotionData()->GetGoalFlags() & 0x008)) {
				const auto& locomotion = hero->GetLocomotionData();
				locomotion->ClearExternalVelocity();
				MoveObject(hero, *locomotion, MoveOrigin::Server, "gravity released");
			}
			if (mLua) {
				mLua->Trace(std::format("GRAVITY release hero={}", it->first));
			}
			it = mGravityPulled.erase(it);
		}
		// In one: pull, and again when the way to go has turned (cos 10 degrees) or the speed changed.
		for (const auto& [heroId, velocity] : wanted) {
			const auto hero = mObjectManager->Get(heroId);
			const auto& locomotion = hero->GetLocomotionData();
			// Skipped only while the hero still has the pull it was given: a walk of its own takes the
			// external velocity off, and the pull is then given again.
			const auto last = mGravityPulled.find(heroId);
			if (last != mGravityPulled.end() && (locomotion->GetGoalFlags() & 0x008) && locomotion->GetExternalLinearVelocity() == last->second) {
				const float speeds = glm::length(last->second) * glm::length(velocity);
				const bool sameWay = speeds > 0.f && glm::dot(last->second, velocity) / speeds > 0.985f &&
					std::abs(glm::length(last->second) - glm::length(velocity)) < 0.05f;
				if (sameWay) {
					continue;
				}
			}
			locomotion->ApplyExternalVelocity(velocity);
			MoveObject(hero, *locomotion, MoveOrigin::Server, "gravity pull");
			mGravityPulled[heroId] = velocity;
			if (mLua) {
				mLua->Trace(std::format("GRAVITY pull hero={} velocity={:.2f},{:.2f},{:.2f} speed={:.2f}", heroId, velocity.x, velocity.y, velocity.z,
					glm::length(velocity)));
			}
		}
	}

	void Instance::GiveDna(const PlayerPtr& picker, const ObjectPtr& pickerHero, const ObjectPtr& dna, int32_t amount) {
		// INFERRED: the picker's player gets it.
		mRewardLedger.AddDna(picker->GetId(), amount);
		ServerEvent event;
		event.mServerEventDef = utils::hash_id("dna_pickup.ServerEventDef");
		event.mObjectId = pickerHero->GetId();
		event.mTargetPoint = dna->GetPosition();
		event.mTextValue = amount;
		SendServerEvent(event);
		if (mLua) {
			mLua->Trace(std::format("LOOT dna pickup player={} object={} amount={} total={}", picker->GetId(), dna->GetId(), amount,
				mRewardLedger.Dna(picker->GetId())));
		}
	}

	bool Instance::PickUpDna(uint32_t dnaId, uint32_t heroId) {
		const auto it = mDnaDrops.find(dnaId);
		const auto dna = mObjectManager->Get(dnaId);
		const auto hero = mObjectManager->Get(heroId);
		if (it == mDnaDrops.end() || !dna || dna->IsMarkedForDeletion() || !hero || !hero->IsPlayerControlled() || hero->GetHealth() <= 0 ||
			hero->IsMarkedForDeletion()) {
			return false;
		}
		const auto picker = GetPlayerByIndex(hero->GetPlayerIndex());
		if (!picker) {
			return false;
		}
		GiveDna(picker, hero, dna, it->second);
		dna->MarkForDeletion();
		mDnaDrops.erase(it);
		return true;
	}

	void Instance::UpdateDnaPickups() {
		if (mDnaDrops.empty()) {
			return;
		}
		// DNA.Noun's trigger: sphereRadius 2 (INFERRED that it, not the noun's box, is the reach).
		constexpr float reach = 2.f;
		for (auto it = mDnaDrops.begin(); it != mDnaDrops.end();) {
			const auto dna = mObjectManager->Get(it->first);
			if (!dna || dna->IsMarkedForDeletion()) {
				it = mDnaDrops.erase(it);
				continue;
			}
			PlayerPtr picker;
			ObjectPtr pickerHero;
			for (const auto& [_, player] : mPlayers) {
				const auto hero = player ? player->GetDeployedCharacterObject() : nullptr;
				if (!hero || hero->GetHealth() <= 0 || hero->IsMarkedForDeletion()) {
					continue;
				}
				if (glm::distance(hero->GetPosition(), dna->GetPosition()) <= reach + hero->GetFootprintRadius()) {
					picker = player;
					pickerHero = hero;
					break;
				}
			}
			if (!picker) {
				++it;
				continue;
			}
			GiveDna(picker, pickerHero, dna, it->second);
			dna->MarkForDeletion();
			it = mDnaDrops.erase(it);
		}
	}

	const LootItem* Instance::GetDroppedItem(uint32_t objectId) const {
		const auto it = mItemDrops.find(objectId);
		return it == mItemDrops.end() ? nullptr : &it->second;
	}

	void Instance::FillLootRewards() {
		mCashOutFallback.clear();
		const auto data = LootTables::Get();
		std::string reason;
		if (!data->Usable()) {
			reason = "loot data not usable (" + data->status + ")";
		} else if (!data->rules) {
			reason = "LootRules.lua not loaded (" + data->status + ")";
		}

		// INFERRED: tier = ceil(d/4) (EpicChance has 18 entries, 72 levels / 4), no cash-out bonus (block
		// 0x84 stays 0), LootFind 0 (no gear stats yet).
		const uint32_t difficulty = std::max<uint32_t>(mDirectorDifficulty, 1);
		const uint32_t tier = DifficultySplit::Of(difficulty).tier;
		std::array<std::optional<LootChances>, CashOutBlock::players> chances {};
		for (const auto& [_, player] : mPlayers) {
			const auto index = player ? player->GetId() : CashOutBlock::players;
			if (index >= CashOutBlock::players || !reason.empty()) {
				continue;
			}
			// The planets nLootRules[1] divides the medal totals by: the levels those totals were summed
			// over (the ledger's count), not the panel's planetsCompleted, which CampaignRun::ClampWon holds
			// at 5 while CHAIN_UNLIMITED lets a chain go on. INFERRED: the original's count past 5 is not
			// known; this keeps the medal average a true average (one item per planet is still capped at 4).
			const uint32_t planets = std::max<uint32_t>(mRewardLedger.LevelsCompleted(index), 1);
			const auto result = data->rules->Chances(planets, tier, mRewardLedger.Medals(index), false, 0.0);
			if (!result) {
				reason = "LootRules: " + result.error();
				break;
			}
			chances[index] = *result;
		}

		if (!reason.empty()) {
			// Loud: the trace, the console and the check verdict cash-out-used-the-game-rules all say so.
			mCashOutFallback = reason;
			std::cout << "LOOT cash-out fell back: " << reason << std::endl;
			if (mLua) {
				mLua->Trace("LOOT cash-out fell back: " + reason);
			}
			mCashOutData.rarifiedChance64.fill(50);
			mCashOutData.purifiedChance74.fill(30);
			FillCashOutRewards();
			return;
		}

		for (const auto& [_, player] : mPlayers) {
			const auto index = player ? player->GetId() : CashOutBlock::players;
			if (index >= CashOutBlock::players || !chances[index]) {
				continue;
			}
			const auto& chance = *chances[index];
			mCashOutData.rarifiedChance64[index] = chance.rareChance;
			mCashOutData.purifiedChance74[index] = chance.epicChance;

			// "~n~ DNA Collected": the DNA collected over the chain (kills, docs/loot.md), not a level reward.
			mCashOutData.dna[index] = static_cast<int32_t>(std::min<int64_t>(mRewardLedger.Dna(index), INT32_MAX));
			// XP before and after (XP EARNED = after - before): the account's, and the chain's award on top
			// (XpAward, INFERRED). The account gets it only at the hand-over, so before stays the account's.
			uint32_t level = 1;
			uint32_t xp = 0;
			if (const auto& user = player->GetUser()) {
				// Read on the game thread without the HTTP thread's lock: aligned u32 fields, at worst a stale
				// figure on the panel (docs/loot.md). A Cash Out not committed yet counts too.
				const auto [viewLevel, viewXp] = user->get_rewards().ViewLevelAndXp(user->get_account());
				level = XpTable::NormaliseLevel(viewLevel);
				xp = XpTable::ClientXp(XpTable::NormaliseXp(viewLevel, viewXp));
			}
			mCashOutData.xpBefore[index] = xp;
			mCashOutData.xpAfter[index] = XpTable::ClientXp(XpAward::Apply(level, xp, mRewardLedger.XpGain(index)).xp);

			// One item per planet completed, at most 4 (nLootRules[1]'s slots; Chain4.swf shows as many),
			// rolled for the chain so far; the rest of the records stay 0. Slot 0 is never empty.
			std::vector<LootItem> items;
			const uint32_t planets = std::max<uint32_t>(mRewardLedger.LevelsCompleted(index), 1);
			const auto slots = std::min<uint32_t>(std::max<uint32_t>(chance.slots, 1), CashOutBlock::slots);
			for (uint32_t slot = 0; slot < slots; ++slot) {
				const auto rolled = RollCashOutItem(difficulty, chance.rareChance, chance.epicChance, planets, data->preferences,
					data->catalog, *mLootRandom);
				if (rolled.source != CashOutSource::Rolled) {
					const auto line = std::format("LOOT cash-out item player={} slot={} source={}", index, slot, CashOutSourceName(rolled.source));
					std::cout << line << std::endl;
					if (mLua) {
						mLua->Trace(line);
					}
					mCashOutFallback += std::format("{}slot {} {}", mCashOutFallback.empty() ? "" : "; ", slot, CashOutSourceName(rolled.source));
				}
				mCashOutData.rolls[index][slot] = CashOutRoll::FromLootItem(rolled.item);
				items.push_back(rolled.item);
			}
			mRewardLedger.StageCashOut(index, std::move(items));
		}

		if (mLua) {
			const auto bytes = mCashOutData.Bytes();
			for (const auto& [_, player] : mPlayers) {
				mLua->Trace(CashOutTrace(bytes, player ? player->GetId() : CashOutBlock::players));
			}
		}
	}

	void Instance::CompleteLevel() {
		if (!Config::GetBool(ConfigKey::CONFIG_LEVEL_END) || !mLevelEnd.Complete()) {
			return;
		}

		const auto now = utils::get_milliseconds();
		mLevelClock.Freeze(now);
		if (mLua) {
			mLua->Trace(std::format("LEVEL complete seconds={:.1f}", mLevelClock.ElapsedMs(now) / 1000.0));
		}

		// The medals, before the vote: its end-of-level panel reads the objective list (0x43ed00).
		std::vector<uint8_t> players;
		for (const auto& [_, player] : mPlayers) {
			players.push_back(player->GetId());
		}
		if (mLevelObjectives && mObjectivesStarted) {
			mLevelObjectives->Score(players);
		}
		const auto records = GetObjectiveRecords();

		// The chain goes on, with the level's kills and damage per player. The medal counts come from
		// the objectives; DNA, XP and loot chances are still the old fixed values (PLAN stage 5).
		mChainData.SetCompleted(true);
		mChainData.SetProgression(CampaignRun::ClampWon(mChainData.GetProgression() + 1u));
		mChainData.SetLevelResults(mLevelResults);
		// The next chain level, for the vote that follows (CHAIN_CONTINUE; nothing with it off).
		PrepareNextLevel();

		// Each player's medals go to the cash-out and to the vote panel's medal columns (ObjectivesComplete).
		const auto medals = MedalCounts::Count(records, [this](uint32_t id) {
			const auto* definition = mLevelObjectives ? mLevelObjectives->GetSystem().Find(id) : nullptr;
			return definition && definition->groupObjective;
		});
		mCashOutData = {};
		mCashOutData.planetsCompleted = mChainData.GetProgression();
		if (Config::GetBool(ConfigKey::CONFIG_LOOT_REWARDS)) {
			// The block's medals are the chain's totals: the client's medal tooltips and nLootRules[1]
			// both divide them by the planets completed (docs/loot.md).
			for (const auto& [_, player] : mPlayers) {
				const auto index = player ? player->GetId() : CashOutBlock::players;
				if (index >= CashOutBlock::players) {
					continue;
				}
				LootMedals level;
				level.gold = medals.gold[index];
				level.silver = medals.silver[index];
				level.bronze = medals.bronze[index];
				const auto won = level.gold + level.silver + level.bronze;
				level.none = records.size() > won ? static_cast<uint32_t>(records.size()) - won : 0;
				mRewardLedger.AddMedals(index, level);
				// The level just won, for the account's chain_progression (SAVE_PROGRESSION, at the hand-over).
				mRewardLedger.RecordWon(index, mChainData.GetLevelIndex());
				// One XpAward per completed level of the chain (INFERRED).
				mRewardLedger.SetXpGain(index, mRewardLedger.XpGain(index) +
					XpAward::ForLevel(std::max<uint32_t>(mDirectorDifficulty, 1), DifficultyTuning::Game()));
				const auto& chain = mRewardLedger.Medals(index);
				mCashOutData.goldMedals[index] = chain.gold;
				mCashOutData.silverMedals[index] = chain.silver;
				mCashOutData.bronzeMedals[index] = chain.bronze;
			}
			FillLootRewards();

			// The vote's end-of-level panel: this level's DNA collected and XP added per player.
			std::array<uint32_t, 4> voteDna {};
			std::array<uint32_t, 4> voteXp {};
			for (const auto& [_, player] : mPlayers) {
				const auto index = player ? player->GetId() : CashOutBlock::players;
				if (index >= CashOutBlock::players) {
					continue;
				}
				voteDna[index] = static_cast<uint32_t>(std::min<int64_t>(mRewardLedger.TakeLevelDna(index), UINT32_MAX));
				const auto award = XpAward::ForLevel(std::max<uint32_t>(mDirectorDifficulty, 1), DifficultyTuning::Game());
				const auto gain = mRewardLedger.XpGain(index);
				const auto before = mCashOutData.xpBefore[index];
				// The level FillLootRewards took xpBefore at: the account's with any Cash Out not committed yet
				// (RewardMailbox::ViewLevelAndXp), so "XP added" and XP EARNED start from the same figures.
				const auto level = player->GetUser() ?
					XpTable::NormaliseLevel(player->GetUser()->get_rewards().ViewLevelAndXp(player->GetUser()->get_account()).first) : 1;
				const auto withLevel = XpAward::Apply(level, before, gain).xp;
				const auto withoutLevel = XpAward::Apply(level, before, gain >= award ? gain - award : 0).xp;
				voteXp[index] = withLevel - withoutLevel;
			}
			mChainData.SetRewards(voteDna, voteXp);
		} else {
			mChainData.ClearRewards();
			mCashOutData.goldMedals = medals.gold;
			mCashOutData.silverMedals = medals.silver;
			mCashOutData.bronzeMedals = medals.bronze;
			mCashOutData.rarifiedChance64.fill(50);
			mCashOutData.purifiedChance74.fill(30);
			FillCashOutRewards();
		}

		if (!mServer) {
			return;
		}
		for (const auto& [_, client] : mServer->GetClients()) {
			if (!records.empty()) {
				mServer->SendObjectivesComplete(client, records, medals);
			}
			// ChainGame subtype 0: the client fades to the chain vote (Dungeon handler 0x450e20 -> 0x4506a0).
			mServer->SendChainGame(client, 0);
			client->SetGameState(GameState::ChainVoting);
		}
		// The vote reads its data (ChainVote 0xA9 subtype 0) once it is in the vote state, after the
		// fade. A DebugPing then has the client answer, and the answer is met with the vote data
		// (Server::OnDebugPing), as the old stand-in did.
		mVotePingAtMs = now + votePingDelayMs;
	}

	void Instance::FailLevel() {
		const auto now = utils::get_milliseconds();
		mLevelClock.Freeze(now);
		if (mLua) {
			mLua->Trace("LEVEL failed: every hero is dead");
		}

		// INFERRED: a lost level ends the chain without its rewards. What else the original did then
		// (timing, a GameOver server event, loot) is not known. The chain's ledger goes, nothing handed
		// over (docs/loot.md).
		mChainData.SetCompleted(false);
		// SAVE_PROGRESSION: the levels won before this one stay won (INFERRED; the client does not say). The
		// choice that cannot lose the player's progress: a grant with only the progression goes to the mailbox.
		KeepProgressionOfLostRun();
		mRewardLedger.Clear();
		if (!mServer) {
			return;
		}
		for (const auto& [_, client] : mServer->GetClients()) {
			// ChainGame subtype 1: the client fades to Game Over (0x450700, HUD_Death.swf), whose Exit
			// takes it back to the spaceship by itself (0x41b510, 0x41b540). There is no retry.
			mServer->SendChainGame(client, 1);
			client->SetGameState(GameState::GameOver);
		}
	}

	bool Instance::AnyHeroAlive() const {
		for (const auto& [_, player] : mPlayers) {
			if (GetSquadState(player).LivingHeroes() > 0) {
				return true;
			}
		}
		return false;
	}

	std::vector<ObjectPtr> Instance::DropTutorialCrystals(const PlayerPtr& player, ObjectPtr hero) {
		std::vector<ObjectPtr> made;
		if (!hero) {
			hero = OverdriveHero(player);
		}
		const auto data = LootTables::Get();
		if (!Config::GetBool(ConfigKey::CONFIG_CATALYST_GATE) || !hero || !data || !mServer || !mLootRandom) {
			if (mLua) {
				mLua->Trace(std::format("CRYSTALS drop: nothing placed (hero={} tables={})", hero != nullptr, data != nullptr));
			}
			return made;
		}

		// 0xa0bb10: the level's difficulty, 2 at least; as many as there are players; each at a random
		// point between 1 and 3 m beyond half the hero's footprint (0x9ead40), dropped for sure (1000).
		const uint32_t difficulty = std::max<uint32_t>(mDirectorDifficulty, 2);
		const size_t count = std::max<size_t>(mPlayers.size(), 1);
		const float inner = hero->GetFootprintRadius() * 0.5f + 1.f;
		for (size_t index = 0; index < count; ++index) {
			const auto level = data->crystals.RollLevel(difficulty, *mLootRandom);
			const auto* crystal = data->crystals.RollCrystal(level, *mLootRandom);
			const auto catalyst = crystal ? CatalystForNoun(crystal->noun) : std::nullopt;
			auto object = catalyst ? mObjectManager->Create(catalyst->GetNounId()) : nullptr;
			if (!object) {
				if (mLua) {
					mLua->Trace(std::format("CRYSTALS drop: no crystal for level={}", level));
				}
				continue;
			}
			const auto& lootData = object->CreateLootData();
			lootData->SetId(mNextLootDropId++);
			lootData->SetCatalyst(*catalyst);
			const auto& interactable = object->CreateInteractableData();
			interactable->SetUsesAllowed(1);
			interactable->SetTimesUsed(0);
			interactable->SetAbility(utils::hash_id("PickUpLoot"));

			const float angle = mLootRandom->Unit() * 6.2831853f;
			const float distance = inner + mLootRandom->Unit() * 2.f;
			glm::vec3 point = hero->GetPosition() + glm::vec3(std::cos(angle), std::sin(angle), 0.f) * distance;
			if (mNavMesh && mNavMesh->IsLoaded()) {
				if (const auto onMesh = mNavMesh->Project(point, mNavMesh->LayerForPoint(), NavMesh::defaultProjectDistance)) {
					point = *onMesh;
				}
			}
			object->SetPosition(point);
			SendObjectCreate(object);
			for (const auto& [_, client] : mServer->GetClients()) {
				mServer->SendLootDataUpdate(client, object, *lootData);
				mServer->SendInteractableDataUpdate(client, object, *interactable);
			}
			if (mLua) {
				mLua->Trace(std::format("CRYSTALS drop object={} player={} noun={} level={} at={:.1f},{:.1f},{:.1f}", object->GetId(),
					player->GetId(), crystal->noun, level, point.x, point.y, point.z));
			}
			made.push_back(object);
		}
		return made;
	}

	size_t Instance::CountBreakables() const {
		size_t count = 0;
		for (const auto& object : mObjectManager->GetActiveObjects()) {
			count += object && !object->IsMarkedForDeletion() && object->IsBreakable() && object->GetHealth() > 0 ? 1 : 0;
		}
		return count;
	}

	size_t Instance::CountObjectiveDestructibles() const {
		size_t count = 0;
		for (const auto& object : mObjectManager->GetActiveObjects()) {
			count += object && !object->IsMarkedForDeletion() && object->IsBreakable() && object->GetHealth() > 0 &&
				object->GetNpcType() == NpcType::Destructible && object->GetMarkerId() != 0 ? 1 : 0;
		}
		return count;
	}

	// ----- Overdrive (game/overdrive.h) -----

	namespace {
		PlayerPtr PlayerWithId(const std::map<int64_t, PlayerPtr>& players, uint32_t id) {
			for (const auto& [_, player] : players) {
				if (player && player->GetId() == id) {
					return player;
				}
			}
			return nullptr;
		}
	}

	// The hero a player's overdrive is about: the deployed one, or (a check's hero is no deck's) the one
	// that asked for it.
	ObjectPtr Instance::OverdriveHero(const PlayerPtr& player) const {
		if (!player) {
			return nullptr;
		}
		if (const auto deployed = player->GetDeployedCharacterObject()) {
			return deployed;
		}
		const auto it = mOverdriveHeroes.find(player->GetId());
		return it != mOverdriveHeroes.end() ? mObjectManager->Get(it->second) : nullptr;
	}

	void Instance::OnOverdriveKill(uint32_t playerId) {
		const auto player = PlayerWithId(mPlayers, playerId);
		if (!player) {
			return;
		}
		const auto hero = OverdriveHero(player);
		const bool couldUse = player->CanUseOverdrive();
		if (player->AddOverdriveKill(hero ? hero->GetAttributeValue(AttributeType::OverdriveBuildup) : 0.f) && !couldUse && player->CanUseOverdrive() && mLua) {
			// The client raises its own OverdriveReady when its copy of the meter fills (0x4e29f0).
			mLua->Trace(std::format("OVERDRIVE ready player={}", player->GetId()));
		}
	}

	bool Instance::RequestOverdrive(const PlayerPtr& player, const ObjectPtr& hero) {
		if (!player || !hero || hero->GetHealth() <= 0 || hero->IsInSquadReserve() || !player->CanUseOverdrive() || !mLua) {
			if (mLua && player) {
				const auto& meter = player->GetOverdrive();
				mLua->Trace(std::format("OVERDRIVE refused player={} energy={:.1f} active={} locked={}", player->GetId(), meter.energy, meter.active,
					meter.locked));
			}
			return false;
		}

		// The Overdrive ability (ability_overdrive.lua): the hero stops and stands for 0.4 s with its
		// overdrive_initiate animation, and nPlayer.StartOverdrive comes 0.3 s in. INFERRED: that the native
		// server answered command 6 with this ability; the client sends the command bare (0x4e84f0) and
		// predicts nothing for it.
		const auto abilityId = utils::hash_id("Overdrive");
		mLua->Trace(std::format("OVERDRIVE request player={} object={}", player->GetId(), hero->GetId()));
		mOverdriveHeroes[player->GetId()] = hero->GetId();
		if (!mLua->GetAbility(abilityId)) {
			return StartOverdrive(player);
		}
		RakNet::CombatData cast {};
		cast.abilityId = abilityId;
		cast.abilityRank = 1;
		cast.cursorPosition = hero->GetPosition();
		cast.targetPosition = hero->GetPosition();
		mHeroWalker->End(hero, "overdrive");
		return UseAbility(hero, cast);
	}

	bool Instance::StartOverdrive(const PlayerPtr& player) {
		const auto hero = OverdriveHero(player);
		if (!player || !hero || hero->GetHealth() <= 0 || !player->StartOverdrive()) {
			return false;
		}

		// modifier_overdrive.lua on the deployed hero: free casts, shorter cooldowns, half the damage taken,
		// immunities, no swap. It ends by itself when the player's overdrive is over (its tick waits on
		// IsOverdriveActive). INFERRED: the client's StartOverdrive (0x9c34e0) asks its deployed hero's
		// modifiers for something after setting the flag; that this is the modifier's request was not read.
		const uint32_t modifier = mLua ? RequestEngineModifier(*mLua, hero->GetId(), "OverdriveModifier") : 0;
		mOverdriveModifiers[player->GetId()] = modifier;
		ServerEvent started;
		started.mServerEventDef = utils::hash_id("overdrive_start.ServerEventDef");
		started.mObjectId = hero->GetId();
		started.mPosition = hero->GetPosition();
		SendServerEvent(started);
		if (mLua) {
			mLua->Trace(std::format("OVERDRIVE start player={} object={} modifier={}", player->GetId(), hero->GetId(), modifier));
		}
		return true;
	}

	void Instance::UpdateOverdrive(float seconds) {
		for (const auto& [_, player] : mPlayers) {
			if (!player || !player->IsOverdriveCharged()) {
				continue;
			}
			const auto hero = OverdriveHero(player);
			// A dead hero's overdrive is over (the modifier ends at its agent's death).
			const bool heroGone = !hero || hero->GetHealth() <= 0;
			const bool ended = heroGone ? player->EndOverdrive()
				: player->TickOverdrive(seconds, hero->GetAttributeValue(AttributeType::OverdriveDuration));
			if (!ended) {
				continue;
			}
			// The modifier's own tick returns when IsOverdriveActive turns false, but only a modifier with the
			// default deactivation ends with its tick here (ModifierSystem's EndsWithTick), and this one's is
			// OnAgentDeath: the self-check found it, and its OverdriveBuildup 1.5, still on the hero. It is
			// ended here. INFERRED: that the native engine ends it when its tick returns.
			if (const auto it = mOverdriveModifiers.find(player->GetId()); it != mOverdriveModifiers.end()) {
				if (mLua) {
					EndEngineModifier(*mLua, it->second);
				}
				mOverdriveModifiers.erase(it);
			}
			if (hero) {
				ServerEvent over;
				over.mServerEventDef = utils::hash_id("overdrive_end.ServerEventDef");
				over.mObjectId = hero->GetId();
				over.mPosition = hero->GetPosition();
				SendServerEvent(over);
			}
			if (mLua) {
				mLua->Trace(std::format("OVERDRIVE end player={} cause={}", player->GetId(), heroGone ? "hero died" : "ran out"));
			}
		}
	}

	void Instance::OnHeroDeath(const ObjectPtr& hero) {
		const auto now = utils::get_milliseconds();
		// The death drop may then turn a health orb into a resurrect orb (director+0x498, 0x9faf90).
		mResurrectOrbs.OnHeroDeath(now);

		for (const auto& [_, player] : mPlayers) {
			if (player->GetDeployedCharacterObject() != hero) {
				continue;
			}
			// The client counts its living heroes from the labs records (0x9c23f0).
			player->SyncCharacterData();
			mDeadHeroSince[player->GetId()] = now;
			if (mLua) {
				mLua->Trace(std::format("HERO dead player={} object={} living={}", player->GetId(), hero->GetId(),
					GetSquadState(player).LivingHeroes()));
			}
		}
	}

	void Instance::UpdateLevelEnd() {
		const auto now = utils::get_milliseconds();
		// The exit opens only with EXIT_CIRCLE on (INFERRED that the original never opened it).
		if (mLevelExit && !mLevelEnd.IsOver() && Config::GetBool(ConfigKey::CONFIG_LEVEL_END) &&
			Config::GetBool(ConfigKey::CONFIG_EXIT_CIRCLE)) {
			mLevelExit->Update(now);
		}

		// RETURN TO SHIP's LevelComplete (BeamOutAtLevelEnd).
		if (Config::GetBool(ConfigKey::CONFIG_LEVEL_END)) {
			UpdateReturnToShip(now);
		}
		if (mReturnToShip.TakeComplete(now)) {
			CompleteLevel();
		}

		if (mVotePingAtMs != 0 && now >= mVotePingAtMs && mServer) {
			mVotePingAtMs = 0;
			for (const auto& [_, client] : mServer->GetClients()) {
				mServer->SendDebugPing(client);
			}
		}

		// Judged only in a level that started, and only for players with heroes.
		if (!mLevelClock.IsStarted() || mLevelEnd.IsOver() || !Config::GetBool(ConfigKey::CONFIG_SQUAD_DEATH)) {
			return;
		}

		bool anyHeroes = false;
		for (const auto& [_, player] : mPlayers) {
			anyHeroes = anyHeroes || player->GetDeployedCharacterObject() != nullptr;
		}
		if (!anyHeroes) {
			return;
		}

		if (mLevelEnd.UpdateSquads(AnyHeroAlive(), now)) {
			FailLevel();
			return;
		}

		// A player whose hero fell picks the next one from the swap HUD (0x421120). Whether the
		// client sends that swap while its hero is dead is not settled (darkspin saw none), so a
		// living hero comes in by itself after a while (INFERRED).
		for (const auto& [_, player] : mPlayers) {
			const auto hero = player->GetDeployedCharacterObject();
			if (!hero || hero->GetHealth() > 0) {
				mDeadHeroSince.erase(player->GetId());
				continue;
			}
			const auto it = mDeadHeroSince.find(player->GetId());
			if (it == mDeadHeroSince.end()) {
				mDeadHeroSince[player->GetId()] = now;
				continue;
			}
			if (now - it->second < deadHeroSwapMs) {
				continue;
			}
			mDeadHeroSince.erase(it);
			const auto reserve = GetSquadState(player).FirstLivingReserve();
			if (reserve < SquadState::slots) {
				if (mLua) {
					mLua->Trace(std::format("AUTOSWAP player={} to={}", player->GetId(), reserve));
				}
				SwapCharacter(player, reserve);
			}
		}
	}

	SquadState Instance::GetSquadState(const PlayerPtr& player) const {
		SquadState squad;
		if (!player) {
			return squad;
		}

		squad.deployedSlot = player->GetCurrentDeckIndex();
		for (uint32_t slot = 0; slot < SquadState::slots; ++slot) {
			const auto& object = player->GetCharacterObject(slot);
			auto& hero = squad.heroes[slot];
			hero.present = object != nullptr;
			// The labs record, as the client reads a hero that is not deployed.
			hero.health = player->GetCharacter(slot).GetHealth();
			if (object) {
				squad.squadSize = slot + 1;
			}
		}

		if (const auto& deployed = player->GetDeployedCharacterObject()) {
			squad.deployedExists = true;
			squad.deployedHealth = deployed->GetHealth();
			squad.deployedSwapDisabled = deployed->GetAttributeValue(AttributeType::SwapDisabled) > 0;
			squad.deployedSilenced = deployed->GetAttributeValue(AttributeType::Silence) > 0;
		}
		return squad;
	}

	void Instance::RequestSwap(const PlayerPtr& player, uint32_t creatureIndex) {
		if (!player) {
			return;
		}

		if (Config::GetBool(ConfigKey::CONFIG_SQUAD_DEATH)) {
			const auto answer = GetSquadState(player).Admit(creatureIndex, GetTime());
			if (answer != SwapAnswer::Allowed) {
				if (mLua) {
					mLua->Trace(std::format("SWAP refused player={} to={} answer={}", player->GetId(), creatureIndex, static_cast<uint32_t>(answer)));
				}
				return;
			}
		}
		SwapCharacter(player, creatureIndex);
	}

	void Instance::UndeployHero(const ObjectPtr& object) {
		// The client removes the object when it is a player's (0xa03b10: flag +0x5c). INFERRED: the
		// hero leaves the world as a reserve hero does, hidden and out of every search.
		if (!object || !object->IsPlayerControlled()) {
			return;
		}
		mHeroWalker->End(object, "undeploy");
		object->SetVisible(false);
		object->SetInSquadReserve(true);
		StopPassive(object);
		SendObjectUpdate(object);
		if (mLua) {
			mLua->Trace(std::format("UNDEPLOY object={}", object->GetId()));
		}
	}

	bool Instance::PickUpResurrectOrb(uint32_t orbId) {
		// The share of its health a resurrect orb brings a hero back with (ResurrectOrbPercentage,
		// 0x1164b04): the director prop file's 0.5, not the compiled 0.25.
		constexpr float resurrectOrbShare = OrbTuning {}.resurrectOrbPercentage;
		// The "full" message goes out at most this often (0x9bce10).
		constexpr uint64_t fullMessageMs = 2000;

		const auto orb = mObjectManager->Get(orbId);
		if (!orb) {
			return false;
		}

		bool revived = false;
		for (const auto& [_, player] : mPlayers) {
			const auto deployed = player->GetDeployedCharacterObject();
			if (!deployed) {
				continue;
			}

			// More with OrbEffectiveness (attribute 68), read from the deployed hero (0xa082c0).
			float share = resurrectOrbShare;
			if (deployed->HasCombatantData()) {
				share *= deployed->GetAttributeValue(AttributeType::OrbEffectiveness) + 1.f;
			}

			// The first dead hero of the squad, in slot order (0x9c3270 -> 0x9c30f0).
			const auto slot = GetSquadState(player).FirstDeadHero();
			const auto hero = slot < SquadState::slots ? player->GetCharacterObject(slot) : nullptr;
			if (!hero) {
				continue;
			}

			const float before = std::max(hero->GetHealth(), 0.f);
			hero->SetHealth(before + hero->GetMaxHealth() * share);
			const auto healed = static_cast<int32_t>(std::ceil(hero->GetHealth() - before));
			if (healed <= 0) {
				continue;
			}

			player->mCharacterData[slot].SetHealth(hero->GetHealth());
			player->SetUpdateBits(PlayerUpdateBits::CharacterBits << slot);
			// It also takes off the "dead" state it fell with (OnObjectDeath, through OnObjectRevived).
			hero->OnResurrect();
			mDeadHeroSince.erase(player->GetId());

			// INFERRED: the client also deploys the revived hero at the orb when it is that player's only
			// living one, which only happens in a group (0xa082c0 calls the server's deploy stub).
			ServerEvent pickup;
			pickup.mServerEventDef = utils::hash_id("resurrect_orb_pickup.ServerEventDef");
			pickup.mObjectId = deployed->GetId();
			pickup.mTargetPoint = orb->GetPosition();
			// The amount healed, shown with the event (0xa082c0 fills +0x58).
			pickup.mTextValue = healed;
			SendServerEvent(pickup);
			SendLabsPlayerUpdate(player);
			if (mLua) {
				mLua->Trace(std::format("RESURRECT player={} slot={} health={}", player->GetId(), slot, healed));
			}
			revived = true;
		}

		const auto now = utils::get_milliseconds();
		if (!revived && now - mResurrectOrbFullMs >= fullMessageMs) {
			mResurrectOrbFullMs = now;
			ServerEvent full;
			full.mServerEventDef = utils::hash_id("resurrect_orb_full.ServerEventDef");
			full.mObjectId = orb->GetId();
			full.mTargetPoint = orb->GetPosition();
			SendServerEvent(full);
		}
		return revived;
	}
}
