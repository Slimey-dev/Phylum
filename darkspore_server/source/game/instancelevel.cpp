// Include
#include "instance.h"

#include "config.h"
#include "enginemodifier.h"
#include "levelencounters.h"
#include "levelexit.h"
#include "levelobjectives.h"
#include "lua.h"
#include "object.h"
#include "objectmanager.h"
#include "serverevent.h"

#include "xptable.h"

#include "raknet/server.h"
#include "sporenet/user.h"
#include "utils/functions.h"

#include <algorithm>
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
				// Its ObjectiveStatus divides by GetRegisteredDestructibles, which is 0 until the server
				// places destructibles.
				return "the server places no destructibles";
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
				roll = MakeCashOutRoll(draw, level, mCashOutData.uniqueChances[index], mCashOutData.rareChances[index]);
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
		mChainData.SetProgression(static_cast<uint8_t>(mChainData.GetProgression() + 1));
		mChainData.SetLevelResults(mLevelResults);

		// Each player's medals go to the cash-out and to the vote panel's medal columns (ObjectivesComplete).
		const auto medals = MedalCounts::Count(records, [this](uint32_t id) {
			const auto* definition = mLevelObjectives ? mLevelObjectives->GetSystem().Find(id) : nullptr;
			return definition && definition->groupObjective;
		});
		mCashOutData = {};
		mCashOutData.goldMedals = medals.gold;
		mCashOutData.silverMedals = medals.silver;
		mCashOutData.bronzeMedals = medals.bronze;
		mCashOutData.planetsCompleted = mChainData.GetProgression();
		mCashOutData.uniqueChances.fill(50);
		mCashOutData.rareChances.fill(30);
		FillCashOutRewards();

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
		// (timing, a GameOver server event, loot) is not known.
		mChainData.SetCompleted(false);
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
