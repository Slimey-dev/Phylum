
// Include
#include "instance.h"
#include "herowalker.h"
#include "pathcut.h"
#include "heropositioncheck.h"
#include "walksends.h"

#include "objectmanager.h"
#include "lua.h"
#include "modifiersystem.h"
#include "castpayment.h"
#include "damageevents.h"
#include "facing.h"
#include "hitdescriptors.h"
#include "actionevents.h"
#include "abilityeventdelivery.h"
#include "passivemodifiers.h"
#include "herodeploy.h"
#include "scripttriggervolumes.h"
#include "serverevent.h"
#include "catalyst.h"
#include "scheduler.h"
#include "config.h"
#include "testenemyring.h"
#include "navigation.h"
#include "levelobjectives.h"
#include "levelexit.h"
#include "levelencounters.h"
#include "leveldestructibles.h"
#include "markersetroll.h"
#include "directorstate.h"
#include "directortuning.h"
#include "triggerarea.h"

#include "raknet/server.h"
#include "sporenet/instance.h"
#include "sporenet/user.h"
#include "utils/functions.h"

#include <algorithm>
#include <iostream>
#include <array>
#include <format>

/*
	eeh... maybe not

	TODO: Rename Game namespace to SporeNet? Same for RakNet?
		Game -> SporeNet
		RakNet -> SporeNet
*/

// Game
namespace Game {
	// CashOutData
	void CashOutData::WriteTo(RakNet::BitStream& stream) const {
		// One copy of all 712 bytes. RakNet never zeroes a stream's new space (BitStream.cpp, both memsets
		// commented out), so bytes skipped with SetWriteOffset went out as old stack or heap memory, and the
		// client read XP, presence and the item records from them.
		const auto bytes = Bytes();
		stream.Write(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned int>(bytes.size()));
	}

	// Instance
	InstancePtr Instance::Create(uint32_t id) {
		return InstancePtr(new Instance(id));
	}

	Instance::Instance(uint32_t id) {
		mData.id = id;
		// The loot rules' own draws (docs/loot.md), apart from utils::random and the director's.
		mLootRandom = std::make_unique<MtLootRandom>(static_cast<uint32_t>(utils::get_milliseconds()) ^ id);
	}

	void Instance::SetLootRandomForCheck(std::unique_ptr<LootRandom> random) {
		mLootRandom = random ? std::move(random) :
			std::make_unique<MtLootRandom>(static_cast<uint32_t>(utils::get_milliseconds()) ^ mData.id);
	}

	Instance::~Instance() {
		Stop();
	}

	bool Instance::Start() {
		Stop();

		CreateWorld();

		// False only with GAME_START_CHECK on, when RakNet could not open the port (Server::start).
		const bool started = mServer->start(mData.hostNetwork.exip.port);
		mGameStartTime = utils::get_milliseconds();
		mScriptsReady = false;
		return started;
	}

	bool Instance::RequestClose(uint64_t nowMs) {
		if (!mServer || !(mServer->IsServing() || mServer->IsOffline())) {
			return false;
		}
		mServer->RequestClose(nowMs);
		return true;
	}

	bool Instance::IsServing() const {
		return mServer && mServer->IsServing();
	}

	void Instance::CreateWorld() {
		CreateLevelSystems();
		mServer = std::make_unique<RakNet::Server>(*this);
	}

	void Instance::CreateLevelSystems() {
		mObjectManager = std::make_unique<ObjectManager>(*this);
		mLua = std::make_unique<Lua>(*this);
		ApplyLuaTrace();
		mModifiers = std::make_unique<ModifierSystem>(*this);
		mTriggerVolumes = std::make_unique<ScriptTriggerVolumes>([this](const sol::main_function& callback, uint32_t volume, uint32_t objectId) {
			mLua->CallCoroutine<void>(nullptr, sol::function(callback), volume, objectId);
		});
		mEventDelivery = std::make_unique<AbilityEventDelivery>(*mLua, *mModifiers);
		mDamageEvents = std::make_unique<DamageEvents>(*mEventDelivery);
		mActionEvents = std::make_unique<ActionEvents>(*mEventDelivery);
		mLevelObjectives = std::make_unique<LevelObjectives>(*mLua);
		mLevelObjectives->SetUpdateSender([this](const ObjectiveUpdate& update) { SendObjectiveUpdate(update); });
		mLevelExit = std::make_unique<LevelExit>(*this);
		mEncounters = std::make_unique<LevelEncounters>(*this);
		mDestructibles = std::make_unique<LevelDestructibles>(*this);
		// Per level, so a chain move (BeginNextLevel) starts the next level with no hero walks, in-range
		// slots or drift anchors of the last one.
		mHeroWalker = std::make_unique<HeroWalker>(*this);
		mHeroPositionCheck = std::make_unique<HeroPositionCheck>(*this);
	}

	void Instance::SetLuaTrace(const std::string& tracePath, const std::string& gapPath, std::function<void(const std::string&)> observer) {
		mLuaTrace = LuaTraceSettings { tracePath, gapPath, std::move(observer) };
		ApplyLuaTrace();
	}

	void Instance::ApplyLuaTrace() {
		if (mLua && mLuaTrace) {
			mLua->SetTracePath(mLuaTrace->tracePath);
			mLua->SetGapLogPath(mLuaTrace->gapPath);
			mLua->SetTraceObserver(mLuaTrace->observer);
		}
	}

	void Instance::StartOffline(const SporeNet::UserPtr& user, std::function<void(std::string_view)> observer) {
		mGameStarted = true;
		mServer->ConnectOffline(user, std::move(observer));
	}

	void Instance::Stop() {
		CancelLevelTasks();
		if (mServer && mServer->is_running()) {
			mServer->stop();
			// wait until it stops
		}

		mServer.reset();
		TearDownLevelSystems();
	}

	void Instance::CancelLevelTasks() {
		if (!mEvents.empty()) {
			auto& scheduler = GetApp().GetScheduler();
			for (uint32_t id : mEvents) {
				scheduler.CancelTask(id);
			}
		}
		mEvents.clear();
	}

	void Instance::TearDownLevelSystems() {
		mHeroWalker.reset();
		mHeroPositionCheck.reset();
		mEncounters.reset();
		mDestructibles.reset();
		mDamageEvents.reset();
		mActionEvents.reset();
		mEventDelivery.reset();
		mModifiers.reset(); // Holds tables that belong to Lua
		mTriggerVolumes.reset(); // Holds Lua functions
		mLevelObjectives.reset(); // Holds the objective scripts' tables
		mLevelExit.reset(); // Holds its agents, which the object manager must outlive
		// Objects before Lua: a trigger volume's passive ability holds Lua tables and functions,
		// which must let go while the Lua state still exists.
		mObjectManager.reset();
		if (mLua) {
			// AddEvent's callbacks hold Lua references; a late task finds nothing (game/luaevents.h).
			mLua->GetEvents().Clear();
		}
		mLua.reset();
	}

	const NavMesh* Instance::GetNavMesh() const {
		return mNavMesh.get();
	}

	void Instance::SetNavMesh(std::shared_ptr<const NavMesh> mesh) {
		mNavMesh = std::move(mesh);
	}

	MarkerPtr Instance::GetMarker(uint32_t id) const {
		auto it = mMarkers.find(id);
		return (it != mMarkers.end()) ? it->second : nullptr;
	}

	PlayerPtr Instance::GetPlayer(int64_t id) const {
		auto it = mPlayers.find(id);
		return (it != mPlayers.end()) ? it->second : nullptr;
	}

	PlayerPtr Instance::GetPlayerByIndex(uint8_t index) const {
		for (const auto& [_, player] : mPlayers) {
			if (player->GetId() == index) {
				return player;
			}
		}
		return nullptr;
	}

	PlayerPtr Instance::AddPlayer(const SporeNet::UserPtr& user, uint8_t index) {
		if (!user) {
			return nullptr;
		}

		auto it = mPlayers.try_emplace(user->get_id());
		if (it.second) {
			it.first->second = std::make_shared<Player>(*this, user, index);
		}

		return it.first->second;
	}

	void Instance::RemovePlayer(int64_t id) {
		mPlayers.erase(id);
	}

	void Instance::RemovePlayerOnItsThread(int64_t id) {
		// The task runs on the game's thread, which Stop joins before this Instance goes; one still queued
		// when the thread ends goes with the server, unrun (the game is being removed then).
		if (mServer && mServer->IsServing()) {
			mServer->add_task([this, id] { mPlayers.erase(id); });
			return;
		}
		mPlayers.erase(id);
	}

	uint32_t Instance::GetId() const {
		return mData.id;
	}

	uint64_t Instance::GetTime() const {
		return mGameTime;
	}

	uint64_t Instance::GetTimeElapsed() const {
		return utils::get_milliseconds() - mGameStartTime;
	}

	ObjectManager& Instance::GetObjectManager() {
		return *mObjectManager;
	}

	const ObjectManager& Instance::GetObjectManager() const {
		return *mObjectManager;
	}

	ModifierSystem& Instance::GetModifiers() {
		return *mModifiers;
	}

	ScriptTriggerVolumes* Instance::GetTriggerVolumes() {
		return mTriggerVolumes.get();
	}

	void Instance::ReportDamage(const DamageReport& hit) {
		mRecentDamage.Record(hit.victim, hit.amount, mGameTime);
		if (mDamageEvents) {
			mDamageEvents->Report(hit);
		}

		// The level's results on the vote's end-of-level panel.
		if (const auto player = PlayerOf(hit.attacker); player < mLevelResults.size()) {
			mLevelResults[player].damageDealt += hit.amount;
		}
		if (const auto player = PlayerOf(hit.victim); player < mLevelResults.size()) {
			mLevelResults[player].damageTaken += hit.amount;
		}
	}

	uint8_t Instance::PlayerOf(uint32_t objectId) const {
		// A hero's pets and shots count for its player: up the owners, a few steps at most.
		constexpr int mostOwners = 4;
		auto object = mObjectManager ? mObjectManager->Get(objectId) : nullptr;
		for (int depth = 0; object && depth < mostOwners; ++depth) {
			if (object->IsPlayerControlled()) {
				return object->GetPlayerIndex();
			}
			const auto owner = object->GetOwnerObject();
			if (owner == object) {
				break;
			}
			object = owner;
		}
		return 0xFF;
	}

	void Instance::ReportDodge(uint32_t victim, uint32_t attacker) {
		if (mDamageEvents) {
			mDamageEvents->ReportDodge(victim, attacker);
		}
	}

	void Instance::ReportUsedAbility(uint32_t agent, uint32_t descriptors) {
		if (mActionEvents) {
			mActionEvents->UsedAbility(agent, descriptors);
		}
	}

	void Instance::ReportCastStarted(uint32_t agent, const Ability& ability) {
		ReportUsedAbility(agent, static_cast<uint32_t>(ability.GetDescriptors()));

		// The client raises StartedNewAction right after UsedAbility, for an ability that needs its
		// agent (0x9e1540: byte +0x5a, raise at 0x9e15e6). It goes out before the script runs, so the
		// new cast never hears its own: Sleeping Cloud's channel answers false to every one, and
		// would end at once (the game's channel works, so the client's new cast does not hear it).
		if (ability.RequiresAgent() && mActionEvents) {
			mActionEvents->StartedNewAction(agent);
		}
	}

	ActionEvents* Instance::GetActionEvents() {
		return mActionEvents.get();
	}

	void Instance::SendAbilityEvent(uint32_t agent, const AbilityEvent& event) {
		if (mEventDelivery && agent != 0) {
			mEventDelivery->SendEvent(agent, event);
		}
	}

	float Instance::GetRecentDamage(uint32_t victim, float cap, float seconds) const {
		const auto window = static_cast<uint64_t>(std::max(seconds, 0.f) * 1000.f);
		return mRecentDamage.Total(victim, mGameTime > window ? mGameTime - window : 0, cap);
	}

	HeroWalker& Instance::GetHeroWalker() {
		return *mHeroWalker;
	}

	HeroPositionCheck& Instance::GetHeroPositionCheck() {
		return *mHeroPositionCheck;
	}

	Lua& Instance::GetLua() {
		return *mLua;
	}

	const Lua& Instance::GetLua() const {
		return *mLua;
	}
	
	void Instance::AddServerTask(std::function<void(void)> task) {
		mServer->add_task(std::move(task));
	}

	void Instance::FireLuaEvent(uint64_t generation, uint32_t id) {
		if (mLua) {
			mLua->FireEvent(generation, id);
		}
	}

	void Instance::AddClientTask(uint8_t id, RakNet::PacketID packet) {
		mServer->add_client_task(id, packet);
	}

	void Instance::OnObjectCreate(const ObjectPtr& object) {
		//
	}

	void Instance::OnObjectDestroy(const ObjectPtr& object) {
		//
	}

	void Instance::OnObjectRevived(const ObjectPtr& object) {
		if (!object) {
			return;
		}
		mKillTally.OnRevived(object->GetId());
		// Its kill is given back, so killing it again counts once (KillCredit, INFERRED).
		if (const auto player = mKillCredit.OnRevived(object->GetId()); player && *player < mLevelResults.size() &&
			mLevelResults[*player].kills > 0) {
			--mLevelResults[*player].kills;
		}

		// What OnObjectDeath set on the body comes off: the "dead" graphics state (creature nouns have no
		// gfxStates, so the client falls back to the default model either way, 0xa18660) and the collision
		// it lost, back to what it had before its death. Behavior_Death's exit asks for collision again
		// through nPhysics.SetObjectAsCollidable, but that is the client's physics body (0xa24400), not
		// this networked flag, and nothing else gave it back. INFERRED: the client never clears
		// mbHasCollision at a creature's death, so the value before it is what the client still holds.
		if (const auto& noun = object->GetNoun(); noun && noun->IsCreature()) {
			SendObjectGfxState(object, 0);
			// Its body stops shots again (Behavior_Death's exit asks the same, when a brain runs it).
			object->SetBodyCollidable(true);
			if (const auto it = mCollisionAtDeath.find(object->GetId()); it != mCollisionAtDeath.end()) {
				object->SetHasCollision(it->second);
				mCollisionAtDeath.erase(it);
			}
		}
	}

	void Instance::OnObjectRemoved(uint32_t id) {
		mKillCredit.Forget(id);
		mCollisionAtDeath.erase(id);
		mDeathResends.Forget(id);
	}

	void Instance::OnObjectDeath(const ObjectPtr& object, bool critical, bool knockback, uint32_t killerId, std::optional<uint32_t> hit) {
		if (!object) {
			return;
		}

		mKillTally.OnDeath(object->GetId());
		// The boss a script named (nGameDirector.SetBossId). OnBossDead marks it, once. A horde's leader
		// is not named here; its fight's end calls OnBossDefeated.
		if (mBoss.IsBoss(object->GetId())) {
			OnBossDead();
		}
		mKillCredit.Forget(object->GetId());
		if (object->IsPlayerControlled()) {
			// INFERRED: no client stop at a death was found; a dead hero walks no further.
			mHeroWalker->End(object, "death");
			OnHeroDeath(object);
		} else if (const auto player = PlayerOf(killerId); player < mLevelResults.size() && object->GetNoun() && object->GetNoun()->IsCreature()) {
			// An enemy a player's hero (or its pet) killed, for the end-of-level panel.
			++mLevelResults[player].kills;
			mKillCredit.OnKill(object->GetId(), player);
			OnOverdriveKill(player);
		}

		// The death drop (0x9ce140 through nGameObject.DropStuffForObject's path, which nothing in the client
		// starts on a death: EA's server did). INFERRED: every enemy with an NPC class counts as a kill for
		// the resurrect orb rule, and drops by its class's dropType bits (an empty list drops every type).
		// The orbs are dropped here; DNA, items and crystals in DropDeathLoot below (docs/loot.md).
		if (const auto& deadNoun = object->GetNoun(); !object->IsPlayerControlled() && deadNoun && deadNoun->IsCreature() &&
			object->GetTeam() != 1) {
			if (const auto& npcClass = deadNoun->GetNonPlayerClassData(); npcClass && !npcClass->IsPet()) {
				mResurrectOrbs.OnKill();
				const auto types = npcClass->GetDropTypes() & static_cast<uint32_t>(DropType::Orbs);
				// The client skips the whole drop, orbs included, for an object marked by MarkCantDropLoot
				// (0x9ce8d0). Only with LOOT_DROPS on does that reach the orbs. It is on by default since
				// 2026-12-01, so a marked object (a doppler or Shadow boss copy, a resurrected mob) drops none.
				const bool marked = !object->CanDropLoot() && Config::GetBool(ConfigKey::CONFIG_LOOT_DROPS);
				if (types != 0 && OrbDropsOn() && !marked) {
					const auto killer = killerId ? mObjectManager->Get(killerId) : nullptr;
					DropLoot(object, killer ? killer : object, static_cast<DropType>(types));
				}
			}
		}

		// The kill's DNA, before the dead one's modifiers end (the Elite bonus reads them).
		if (Config::GetBool(ConfigKey::CONFIG_LOOT_REWARDS)) {
			if (Config::GetBool(ConfigKey::CONFIG_LOOT_DROPS)) {
				DropDeathLoot(object, killerId);
			} else {
				CreditKillDna(object, killerId);
			}
		}

		// Before the dead one's modifiers end, since they hear it too (modifier_gravityorb_passive).
		// Approximate: the radius is not known; 20 m is the distance modifier_arborealmight checks.
		constexpr float nearbyDeathRadius = 20.f;
		if (mActionEvents) {
			std::vector<DeathWitness> witnesses;
			for (const auto& nearby : mObjectManager->GetObjectsInRadius(BoundingSphere(object->GetPosition(), nearbyDeathRadius), {})) {
				witnesses.push_back({ nearby->GetId(), glm::distance(nearby->GetPosition(), object->GetPosition()) });
			}
			mActionEvents->NearbyDeath(object->GetId(), witnesses);
		}

		mModifiers->OnAgentDeath(object->GetId());

		// The dead walk no more.
		if (const auto& locomotion = object->GetLocomotionData(); locomotion && !object->IsPlayerControlled()) {
			locomotion->Stop();
			MoveObject(object, *locomotion, MoveOrigin::Server, "death");
		}

		// A dead mob's cast that needs it ends now, before its death animation goes out, as the client's
		// death leaf ends the ability its brain started (EndsWithAgentDeath). Left to run, a Zelem's Blink
		// teleported its corpse and fired, and a dead Reparatron's Repair went on and raised the corpse it
		// worked on (1-1, objects 300 and 299). A hero has no brain: its casts are left to end on their
		// own, since ending them ran their Deactivate steps, which undid the stats a resurrect needed.
		// INFERRED: a hero's summon (pet) is treated as a mob here. 0x9d6860 gives it the creature tree,
		// so its death leaf would stop its cast too, but that was not stepped.
		// Ending a cast runs its Deactivate step and drops what it would do after its next wait, so a shot
		// whose damage comes after its timetohit wait deals none once its shooter died. (Merged: the sync
		// track's wider rule, every cast but a finishOnDeath one, is this one; it covered the same Blink and
		// Repair cases, and 0xa20dd0 skips a cast that released its agent.)
		const auto& deadNoun = object->GetNoun();
		const bool deadCreature = deadNoun && deadNoun->IsCreature();
		if (!object->IsPlayerControlled() && deadCreature) {
			EndCastsAtDeath(object);
		}

		// A mob whose brain runs nBehavior_Death gets its death animation and its body's end from it
		// (SetAnimationStateToDeath, the critical kill's 3.1 s, the 10 s wait and 5 s fade). The client
		// itself sends no death animation of its own: every SetAnimationState it sends comes from a Lua
		// binding (0xa1fdd0's callers), so sending one here too played two, a different one on crits.
		const auto* deadAI = object->GetAI();
		const bool scriptedDeath = !object->IsPlayerControlled() && deadAI && deadAI->RunsDeathBehavior();

		// A mob's body goes after a while. Approximate: the time is not known yet.
		if (!object->IsPlayerControlled() && deadCreature) {
			mCorpses.push_back({ object, utils::get_milliseconds(), scriptedDeath });
		}

		SendObjectGfxState(object, utils::hash_id("dead"));

		const auto& noun = object->GetNoun();
		if (noun) {
			if (noun->IsCreature()) {
				// Kept for a revive (OnObjectRevived). The first death's: a second one finds it cleared.
				mCollisionAtDeath.try_emplace(object->GetId(), object->HasCollision());
				object->SetHasCollision(false);
			}

			const auto& animation = noun->GetCharacterAnimation();
			if (hit) {
				// Kept on the victim now, not only by nGameObject.TakeDamage's caller after the hit: every hit
				// that kills (a C++ one too) leaves the bits the death is picked from.
				mLua->CreatePrivateTable(object->GetId())[HitDescriptors::privateKey] = *hit;
			}
			if (animation && !scriptedDeath && hit && object->HasCombatantData()) {
				// The death SetAnimationStateToDeath picks from the same hit (0xa018d0), which nBehavior_Death
				// then asks for 50 ms later and is not sent again. A placeholder here (the melee critical
				// death for every critical kill) and the family's 50 ms later blended the fall into another.
				// A mob that runs nBehavior_Death (scriptedDeath) gets its one death animation from the
				// behavior, which picks it from the bits kept above.
				uint32_t deathState = HitDescriptors::fallbackDeathState;
				for (const auto type : HitDescriptors::DeathAnimations(*hit)) {
					if (const auto [death, _] = animation->GetAnimationData(type); death != 0) {
						deathState = death;
						break;
					}
				}
				SendDeathAnimation(object, deathState);
			} else if (animation && !scriptedDeath) {
				uint32_t deathState = 0;
				if (critical) {
					// replace 0 with damage type
					uint8_t type = 0 * static_cast<uint8_t>(critical);
					type += static_cast<uint8_t>(knockback);

					std::tie(deathState, std::ignore) = animation->GetAnimationData(
						utils::enum_helper<CharacterAnimationType>::next(CharacterAnimationType::MeleeCriticalDeath, type)
					);
				} else {
					std::tie(deathState, std::ignore) = animation->GetAnimationData(CharacterAnimationType::MeleeDeath);
				}

				if (deathState == 0) {
					std::tie(deathState, std::ignore) = animation->GetAnimationData(CharacterAnimationType::Death);
				}

				if (deathState != 0) {
					SendDeathAnimation(object, deathState);
				}
			}

			// Not a hero's body: its player still holds it, the next hero comes in where it lies
			// (DeployNextCreature, 0xa04610) and a resurrect orb brings it back.
			if (critical && !object->IsPlayerControlled() && !scriptedDeath && !object->IsBreakable()) {
				object->MarkForDeletion();
			}
		}

		// A broken machine (LEVEL_BREAKABLES) stays where it stood, in its "dead" graphics state (the
		// broken prefab, sent above), and runs its AIDefinition's death ability as the client's tree would
		// (0xa21aa0): InstrumentDeath2 or InstrumentDeath, an explosion event, damage to the machines
		// around it (ValidateFriendlyTarget with its own team, 0: a chain of machines breaks together)
		// and the "dead" state again; the script then waits for ever, holding its agent.
		if (object->IsBreakable()) {
			const auto& definition = noun ? noun->GetAIDefinition() : nullptr;
			const auto ability = definition && mLua ? mLua->GetAbility(definition->GetDeathAbility()) : nullptr;
			if (mLua) {
				mLua->Trace(std::format("BREAK object={} noun={} killer={} ability={}", object->GetId(), noun ? noun->GetName() : "-", killerId,
					ability ? ability->GetName() : "none"));
			}
			if (ability) {
				ability->Tick(object, nullptr, object->GetPosition(), 1);
			}
		}

		// Last, once the death is final: StayAlive counts a hero's, DefeatAllMonsters reads the kill
		// percent the death has just moved.
		if (mLevelObjectives && mObjectivesStarted) {
			mLevelObjectives->RaiseDeath(object->GetId(), killerId);
		}
	}

	void Instance::EndCastsAtDeath(const ObjectPtr& object) {
		auto& lua = *mLua;
		const auto& casts = lua.GetRunningCasts();
		for (const auto& entry : casts.Of(object->GetId())) {
			if (!casts.IsRunning(entry)) {
				continue;
			}
			const sol::table context = lua.GetCastContext(entry.thread);
			if (!context.valid()) {
				continue;
			}
			const sol::optional<sol::table> ability = context["ability"];
			const auto script = ability ? lua.GetAbility(ability->get_or<uint32_t>("id", 0)) : nullptr;
			// One that let go of its agent (nAbility.ReleaseAgent, 0xa65360 clears +0x2c) runs on: a hail's
			// later shots, a drain's ticks.
			const bool released = context.get_or("agentReleased", false);
			if (script && EndsWithAgentDeath(script->RequiresAgent() && !released, script->FinishOnDeath())) {
				lua.Trace(std::format("CAST ended by death ability={} object={}", script->GetId(), object->GetId()));
				// At its next wait when the dying one's own cast dealt the blow (Lua::EndCast).
				lua.EndCast(entry.thread);
			}
		}
	}

	void Instance::OnPlayerStart(const PlayerPtr& player) {
		std::cout << "Player Start" << std::endl;

		// Done here rather than at start, because this blocks the thread that talks to the
		// client and should not happen while the client is loading the level.
		if (!mScriptsReady) {
			const auto setupStart = utils::get_milliseconds();
			mLua->Initialize();
			const auto preloadStart = utils::get_milliseconds();
			mLua->PreloadAbilities();
			std::cout << "Script setup took " << (preloadStart - setupStart) << " ms, loading abilities took "
				<< (utils::get_milliseconds() - preloadStart) << " ms." << std::endl;
			mScriptsReady = true;
		}

		mGameStarted = LoadLevel();

		if (mGameStarted) {
			std::string levelName = mChainData.GetName().data();

			// create level objects and whatnot
			// The obelisks of the variant chosen for this run (the "obelisks" group), once per level: each
			// arriving player runs this.
			Markerset markerset;
			const bool makeObelisks = !mObelisksCreated;
			mObelisksCreated = true;
			for (const auto& name : makeObelisks ? ChooseMarkersets() : std::vector<std::string> {}) {
				if (!mLevel.GetMarkerset(name, markerset)) {
					continue;
				}

				const auto& healthObelisks = markerset.GetMarkersByType(utils::hash_id("prefab_health_obelisk.Noun"));
				for (const auto& marker : healthObelisks) {
					mObjectManager->Create(marker);
				}

				const auto& bossObelisks = markerset.GetMarkersByType(utils::hash_id("prefab_boss_obelisk.Noun"));
				for (const auto& marker : bossObelisks) {
					mObjectManager->Create(marker);
				}
			}

			constexpr std::array<const char*, 2> designSets { "_design", "_design_spawners" };
			std::vector<MarkerPtr> teleporterMarkers;
			for (const char* designSet : designSets) {
				if (mLevel.GetMarkerset(levelName + designSet + ".Markerset", markerset)) {
					for (const auto& marker : markerset.GetMarkers()) {
						mMarkers[marker->GetId()] = marker;
						if (marker->GetTeleporterData()) {
							teleporterMarkers.push_back(marker);
						}
					}
				}
			}

			// Each player that arrives runs this, so the teleporters are made once per game. Only those
			// whose noun names a passive (the game's teleporter script) and whose destination is a marker
			// of this level: TunnelTeleporter has no script and no network component, and a destination
			// of 0 would send a hero to the world's origin.
			if (!mTeleportersCreated) {
				mTeleportersCreated = true;
				for (const auto& marker : teleporterMarkers) {
					const auto destinationId = marker->GetTeleporterData()->GetDestinationId();
					const auto noun = NounDatabase::Instance().Get(marker->GetNoun());
					const auto passive = noun ? PassiveModifiers::NamedBy(*noun) : 0;

					const char* skipped = nullptr;
					if (passive == 0) {
						skipped = "its noun runs no teleporter script";
					} else if (!GetMarker(destinationId)) {
						skipped = "its destination is not a marker of this level";
					}

					std::cout << "Teleporter " << marker->GetNounName() << " " << marker->GetId() << " -> " << destinationId;
					if (skipped) {
						std::cout << " skipped: " << skipped << std::endl;
						continue;
					}

					const auto& teleporter = mObjectManager->Create(marker);
					std::cout << (teleporter ? "" : " not created") << " passive=" << passive << std::endl;
				}
			}

			// The director's spawn points, once per game: each arriving player runs this.
			if (!mDirectorBuilt) {
				mDirectorBuilt = true;
				BuildDirectorSpawner();
			}

			// The level's way out (LevelExitPoint), once per game.
			if (!mLevelExitCreated && Config::GetBool(ConfigKey::CONFIG_LEVEL_END)) {
				mLevelExitCreated = true;
				std::vector<MarkerPtr> markers;
				for (const auto& [_, marker] : mMarkers) {
					markers.push_back(marker);
				}
				mLevelExit->Create(markers);

				// For testing the level's end while no boss spawns.
				if (Config::GetBool(ConfigKey::CONFIG_TEST_EXIT_OPEN)) {
					OnBossDead();
				}
			}

			// The level's destructibles (LEVEL_DESTRUCTIBLES), once per level, from the markersets the client
			// loads (not the server's own pick: with MARKERSET_CLIENT_ROLL off or a forced markerset the two
			// differ, and a machine belongs by the plate the client draws). Made after every other level
			// object, so those keep the object ids they always had.
			if (mDestructibles && Config::GetBool(ConfigKey::CONFIG_LEVEL_DESTRUCTIBLES)) {
				mDestructibles->Create(mLevel, ClientDrawnMarkersets());
			}

			// After the obelisks: TouchAllObelisks counts them in its Init.
			StartLevelObjectives();

			SpawnTestEnemies(player);

			// A level reached by Continue: the client rebuilt its HUD at the last level's end, so the
			// catalysts the player still holds go again ("Catalysts persist through an entire chain",
			// tip 0x0b4c36f9) with the next labsPlayer update.
			if (mReachedByContinue) {
				player->SetUpdateBits(PlayerUpdateBits::CrystalMask);
				if (mLua) {
					mLua->Trace(std::format("LEVEL catalysts resent player={}", player->GetId()));
				}
			}
		}

		// mLua->LoadFile("data/serverdata/lua/player_start.lua");

		SendWorldTo(player);
	}

	void Instance::SendWorldTo(const PlayerPtr& player) {
		// The squad waits in reserve until its deploy, the SwapCharacter that follows OnPlayerStart
		// (Server, GameState::Dungeon), which starts the deployed hero's passive. Marked before the heroes
		// are first sent, so no passive starts at their create: Wraith's Crushing Dread started there
		// and the deploy's swap ended it in the same update, before its Tick had stored what its
		// Deactivate looks up (an ERROR at every level start).
		for (uint32_t i = 0; i < 3; ++i) {
			if (const auto& characterObject = player->GetCharacterObject(i)) {
				characterObject->SetInSquadReserve(true);
			}
		}

		// The level's objectives, as Init left them (the client lists them on its HUD).
		const auto& client = mServer->GetClient(player->GetId());
		if (client) {
			if (const auto records = GetObjectiveRecords(); !records.empty()) {
				mServer->SendObjectivesInitForLevel(client, records);
			}

			// Create all existing objects
			for (const auto& object : mObjectManager->GetActiveObjects()) {
				// Create object in client
				SendObjectCreate(object);
				if (mLua) {
					const auto& at = object->GetPosition();
					mLua->Trace(std::format("SPAWN object={} noun={} at={:.1f},{:.1f},{:.1f}", object->GetId(),
						object->GetNoun() ? object->GetNoun()->GetName() : "-", at.x, at.y, at.z));
					TraceFootprint(object);
				}

				// Apply effects

			}
		}

		// Create creatures
		glm::vec3 spawnpoint {};
		if (player->GetId() < mPlayerSpawnpoints.size()) {
			spawnpoint = mPlayerSpawnpoints[player->GetId()];
		}

		// Force send character objects so the client can find them when swapping.
		for (uint32_t i = 0; i < 3; ++i) {
			const auto& characterObject = player->GetCharacterObject(i);
			if (!characterObject) {
				continue;
			}

			mHeroWalker->End(characterObject, "levelstart", spawnpoint);
			characterObject->SetPosition(spawnpoint);
			// The server put it there, not a walk: the next stamp is no jump from the old anchor (DRIFT).
			mHeroPositionCheck->Excuse(characterObject->GetId());
			// Only the deployed hero is in the world; the others wait hidden until a swap brings them
			// in (Darkspin does the same). Shown, they stood at the spawn with name labels and could
			// be clicked as a cast's target.
			const bool deployed = i == player->GetCurrentDeckIndex();
			characterObject->SetVisible(deployed);
			characterObject->SetInSquadReserve(!deployed);
			if (!deployed) {
				// No passive started at its create (see above). Left on, parked Sage grew saplings that
				// followed it, and parked Char's passive kept hitting the mob beside the spawn.
				StopPassive(characterObject);
			}

			characterObject->SetAttributeValue(AttributeType::InvisibleToSecurityTeleporters, 1);

			SendObjectUpdate(characterObject);
		}
	}

	void Instance::SetScriptsReady(bool ready) {
		mScriptsReady = ready;
	}

	uint32_t Instance::AddTask(uint32_t delay, std::function<void(uint32_t)> task) {
		auto id = GetApp().GetScheduler().AddTask(delay, task);
		mEvents.insert(id);
		return id;
	}

	void Instance::CancelTask(uint32_t id) {
		GetApp().GetScheduler().CancelTask(id);
		mEvents.erase(id);
	}

	bool Instance::ServerUpdate() const {
		return (utils::get_milliseconds() - mGameTime) >= 10;
	}

	bool Instance::Update() {
		// It is safe to send packets in this function.
		auto newGameTime = utils::get_milliseconds();

		if (auto delta = (newGameTime - mGameTimeLua); delta >= 1) {
			mGameTimeLua = newGameTime;
			mLua->Update();
			SendPendingCreates();
		}

		if (auto delta = (newGameTime - mGameTime); delta >= 50) {
			mGameTime = newGameTime;
			mModifiers->Update();
			SendPendingCreates();
			mObjectManager->Update(delta / 1000.f); // Maybe send update time so we can compensate for lag?
			UpdateWalkers();
			mHeroWalker->Update(newGameTime);
			mHeroPositionCheck->Tick(newGameTime);
			UpdateOverdrive(delta / 1000.f);
			UpdateDeathAnimations(newGameTime);

			// The director looks at where the heroes are four times a second.
			if (newGameTime - mDirectorTime >= 250) {
				mDirectorTime = newGameTime;
				UpdateDirector();
			}
			UpdateEncounters();

			// Bodies whose time is up go, unless something brought them back.
			std::erase_if(mCorpses, [this, newGameTime](const auto& corpse) {
				const auto object = corpse.object.lock();
				if (!object || object->IsMarkedForDeletion() || object->GetHealth() > 0) {
					return true;
				}
				const auto deadline = corpse.scripted ?
					ScriptedCorpseDeadline(corpse.deathMs, mLua->GetDeathTimerEndMs(object->GetId())) :
					corpse.deathMs + corpseMilliseconds;
				if (newGameTime < deadline) {
					return false;
				}
				object->MarkForDeletion();
				return true;
			});

			UpdateOrbs();
			UpdateDnaPickups();
			UpdateGravityPulls();
			UpdateLevelEnd();

			for (const auto& [_, player] : mPlayers) {
				SendLabsPlayerUpdate(player);
			}

			return true;
		}

		return false;
	}

	// The level's enemy nouns that really exist. There are six slots (3 minions, 3 specials),
	// and unused ones hold the hash of an empty name, which ObjectManager::Create would accept.
	std::vector<DirectorClassEntry> Instance::GetDirectorEntries(const std::vector<DirectorClass>& classes) const {
		const auto& nouns = NounDatabase::Instance();
		std::vector<DirectorClassEntry> entries;
		for (const auto& directorClass : classes) {
			const auto& name = directorClass.GetNounName();
			if (name.empty()) {
				continue;
			}

			const uint32_t id = utils::hash_id(name);
			const auto noun = nouns.Get(id);
			if (!noun) {
				// Only worth a word when this run could have used it: the tier 2 and 3 nouns are filed
				// under their hashes and are not found by name yet (docs/director.md).
				const auto minLevel = static_cast<uint32_t>(std::max(directorClass.GetMinLevel(), 0));
				const auto maxLevel = static_cast<uint32_t>(std::max(directorClass.GetMaxLevel(), 0));
				if (minLevel <= mDirectorDifficulty && mDirectorDifficulty <= maxLevel) {
					std::cout << "Director: the server has no noun " << name << std::endl;
				}
				continue;
			}

			const auto& npcClass = noun->GetNonPlayerClassData();
			entries.push_back({
				id,
				static_cast<uint32_t>(std::max(directorClass.GetMinLevel(), 0)),
				static_cast<uint32_t>(std::max(directorClass.GetMaxLevel(), 0)),
				directorClass.IsHordeLegal(),
				npcClass ? npcClass->GetChallengeValue() : 0
			});
		}
		return entries;
	}

	const std::vector<std::string>& Instance::ChooseMarkersets() {
		if (!mChosenMarkersets.empty()) {
			return mChosenMarkersets;
		}

		// One markerset of each variant group, picked by weight as the client's 0x9d6340 does; group
		// "none" always loads. With MARKERSET_CLIENT_ROLL on, by the client's own roll from the seed it
		// is sent (game/markersetroll.h); off, the server rolls its own pick on the director's stream,
		// so the client may show another variant's scenery. DIRECTOR_FORCE_MARKERSETS names markersets
		// to take instead of the roll, for testing one horde (with the server's roll, 5 runs in 9 of 1-1
		// have none).
		const auto& forced = Config::Get(ConfigKey::CONFIG_DIRECTOR_FORCE_MARKERSETS);
		const auto isForced = [&forced](const std::string& name) {
			for (size_t start = 0; start < forced.size();) {
				const size_t comma = std::min(forced.find(',', start), forced.size());
				const size_t first = forced.find_first_not_of(' ', start);
				const size_t last = forced.find_last_not_of(' ', comma - 1);
				if (first < comma && last != std::string::npos && last >= first &&
					utils::string_iequals(forced.substr(first, last - first + 1), name)) {
					return true;
				}
				start = comma + 1;
			}
			return false;
		};

		// MARKERSET_CLIENT_ROLL: the client's own roll, from the seed and mask it is sent in GamePrepareForStart.
		if (Config::GetBool(ConfigKey::CONFIG_MARKERSET_CLIENT_ROLL)) {
			std::vector<VariantEntry> entries;
			for (const auto& entry : mLevel.GetMarkersetEntries()) {
				entries.push_back({ entry.name, entry.group, entry.weight, {} });
			}
			const uint32_t seed = mChainData.GetMarkerSet();
			const auto roll = RollClientVariants(entries, seed, variantMarkersetMask);
			for (const auto& entry : entries) {
				if (IsUnrolledVariantGroup(entry.group)) {
					mChosenMarkersets.push_back(entry.name);
				}
			}
			for (const auto& group : roll.groups) {
				// The forced one of the group, when DIRECTOR_FORCE_MARKERSETS names one (for testing: the
				// client then still draws its own pick's scenery).
				std::string chosen = group.chosen;
				for (const auto& entry : entries) {
					if (!IsUnrolledVariantGroup(entry.group) && utils::hash_id(entry.group) == group.groupHash && isForced(entry.name)) {
						chosen = entry.name;
					}
				}
				if (chosen.empty()) {
					std::cout << "Director: no markerset for group " << group.group << " (client roll " << group.draw << ")" << std::endl;
					continue;
				}
				mChosenMarkersets.push_back(chosen);
				std::cout << "Director: markerset " << chosen << " for group " << group.group << " (client roll "
					<< group.draw << ", seed " << seed << ")" << std::endl;
			}
			return mChosenMarkersets;
		}

		std::map<std::string, std::vector<const MarkersetEntry*>> groups;
		for (const auto& entry : mLevel.GetMarkersetEntries()) {
			if (entry.group.empty() || utils::string_iequals(entry.group, "none")) {
				mChosenMarkersets.push_back(entry.name);
			} else {
				groups[entry.group].push_back(&entry);
			}
		}

		for (const auto& [group, entries] : groups) {
			float total = 0.f;
			for (const auto* entry : entries) {
				total += std::max(entry->weight, 0.f);
			}
			if (total <= 0.f) {
				continue;
			}

			float roll = mDirectorRandom.Unit() * total;
			const MarkersetEntry* chosen = entries.back();
			for (const auto* entry : entries) {
				roll -= std::max(entry->weight, 0.f);
				if (roll < 0.f) {
					chosen = entry;
					break;
				}
			}
			for (const auto* entry : entries) {
				if (isForced(entry->name)) {
					chosen = entry;
				}
			}
			mChosenMarkersets.push_back(chosen->name);
			std::cout << "Director: markerset " << chosen->name << " for group " << group << std::endl;
		}
		return mChosenMarkersets;
	}

	const std::vector<std::string>& Instance::ClientDrawnMarkersets() {
		if (!mClientDrawnMarkersets) {
			std::vector<VariantEntry> entries;
			for (const auto& entry : mLevel.GetMarkersetEntries()) {
				entries.push_back({ entry.name, entry.group, entry.weight, {} });
			}
			mClientDrawnMarkersets = Game::ClientDrawnMarkersets(entries, mChainData.GetMarkerSet(), variantMarkersetMask,
				Config::GetBool(ConfigKey::CONFIG_MARKERSET_CLIENT_ROLL));
		}
		return *mClientDrawnMarkersets;
	}

	void Instance::BuildDirectorSpawner() {
		std::vector<std::pair<std::string, Markerset>> markersets;
		for (const auto& name : ChooseMarkersets()) {
			Markerset markerset;
			if (mLevel.GetMarkerset(name, markerset)) {
				markersets.emplace_back(name, std::move(markerset));
			}
		}

		// The client drops every spike point inside a horde or boss trigger's area at load (0x9fd490),
		// so the arena of a horde gets no spike as well. Wander points stay.
		std::vector<SpawnTriggerArea> triggerAreas;
		for (const auto& [_, markerset] : markersets) {
			const auto areas = SpawnTriggerAreas(markerset);
			triggerAreas.insert(triggerAreas.end(), areas.begin(), areas.end());
		}

		const bool encounters = Config::GetBool(ConfigKey::CONFIG_DIRECTOR_ENCOUNTERS);
		size_t droppedSpikes = 0;
		for (const auto& [name, markerset] : markersets) {
			std::vector<DirectorSpawner::SpikePoint> spikePoints;
			std::vector<uint32_t> spikeSections;
			for (const auto& marker : markerset.GetMarkers()) {
				switch (ClassifySpawnMarker(marker->GetNoun())) {
					case DirectorSpawnKind::Wanderer:
						mMarkers[marker->GetId()] = marker;
						mDirectorSpawner.AddWanderPoint(marker->GetPosition(), marker->GetSpawnSection());
						break;

					case DirectorSpawnKind::Spike:
						if (InSpawnTriggerArea(marker->GetPosition(), triggerAreas)) {
							++droppedSpikes;
							break;
						}
						mMarkers[marker->GetId()] = marker;
						spikePoints.push_back({ marker->GetPosition(), marker->GetOrientation() });
						spikeSections.push_back(marker->GetSpawnSection());
						break;

					default:
						// Hordes and the boss are LevelEncounters' (below).
						break;
				}
			}

			if (!spikePoints.empty()) {
				mDirectorSpawner.AddSpikeSet(name, std::move(spikePoints), MostCommonSection(spikeSections));
			}
			if (encounters) {
				mEncounters->AddMarkerset(name, markerset);
			}
		}

		if (encounters) {
			const auto join = [](std::vector<DirectorClassEntry> first, const std::vector<DirectorClassEntry>& second) {
				first.insert(first.end(), second.begin(), second.end());
				return first;
			};

			EncounterDirector director;
			director.pool = &mDirectorPool;
			director.random = &mDirectorRandom;
			director.difficulty = mDirectorDifficulty;
			director.assetMinions = join(GetDirectorEntries(mLevel.GetConfig().GetMinions()), GetDirectorEntries(mLevel.GetPlanetConfig().GetMinions()));
			director.levelBosses = GetDirectorEntries(mLevel.GetConfig().GetBosses());
			director.planetBosses = GetDirectorEntries(mLevel.GetPlanetConfig().GetBosses());
			director.captains = GetDirectorEntries(mLevel.GetConfig().GetCaptains());
			// The leader the vote preloaded (CHAIN_CONTINUE or PRE_RUN_VOTE_FROM_LEVEL); with both off the
			// encounter's own roll, as before.
			director.preparedLeader = UsesPreparedLeader() ? mPreparedLeader : 0;
			mEncounters->SetDirector(std::move(director));
			mEncounters->CreateDoors();
		}

		std::cout << "Director: " << mDirectorSpawner.GetWanderPointCount() << " wander points, "
			<< mDirectorSpawner.GetSpikeSetCount() << " spike sets, " << droppedSpikes
			<< " spike points dropped inside horde and boss areas" << std::endl;

		// On a level with a navmesh, spawns go where the client's SpawnCreature puts them (0x9fb180):
		// scattered up to 10 m along +x and +y, on the creature's layer, reachable from the point.
		mDirectorSpawner.SetPlacement([this](uint32_t noun, const glm::vec3& point, DirectorRandom& random) -> std::optional<glm::vec3> {
			const auto* mesh = GetNavMesh();
			const auto data = mesh ? NounDatabase::Instance().Get(noun) : nullptr;
			if (!data) {
				return std::nullopt;
			}
			const float radius = Object::GetNounFootprintRadius(*data);
			const uint32_t layer = mesh->LayerForRadius(radius);
			// Not on top of a live creature, nor of one placed earlier in the same wave: two spawns from
			// neighbouring points stood 0.1 m apart, which the client's movers pushed apart and the server
			// never learned (play test 5, objects 88 and 92). DirectorSpawner::Update places a whole wave
			// before UpdateDirector creates any of it, so the wave's own are kept in mDirectorWave.
			// INFERRED stand-in for the client's physics test of the try (see ScatterSpawn).
			const auto placed = ScatterSpawn(*mesh, layer, point, spawnScatter, [&random] { return random.Unit(); },
				[this, radius](const glm::vec3& at) { return SpawnRoom(at, radius, mDirectorWave); });
			mDirectorWave.push_back({ placed, radius });
			return placed;
		});
	}

	float Instance::SpawnRoom(const glm::vec3& at, float radius, const std::vector<SpawnFootprint>& placed) const {
		// The query tests each object's bounding box against the circle, so a big creature whose box
		// reaches it is found whatever its size; the margin is for a footprint (preset extents) wider
		// than its box. INFERRED: 15 m, the sweep's largest target (ObjectManager::SweepObjects); a
		// creature whose footprint reaches further than both is not seen.
		constexpr float footprintMargin = 15.f;
		std::vector<SpawnFootprint> others = placed;
		for (const auto& other : mObjectManager->GetObjectsInRadius(BoundingSphere(at, radius + footprintMargin), {})) {
			const auto& noun = other->GetNoun();
			if (!noun || !noun->IsCreature() || !other->HasCombatantData() || other->GetHealth() <= 0) {
				continue;
			}
			others.push_back({ other->GetPosition(), other->GetFootprintRadius() });
		}
		return SpawnClearance(at, radius, others);
	}

	void Instance::UpdateDirector() {
		// Nothing more comes once the level is won or lost.
		if (!mDirectorBuilt || !Config::GetBool(ConfigKey::CONFIG_DIRECTOR_SPAWNS) || mLevelEnd.IsOver()) {
			return;
		}

		std::vector<glm::vec3> heroes;
		float health = 0.f;
		float maxHealth = 0.f;
		for (const auto& [_, player] : mPlayers) {
			const auto& hero = player->GetDeployedCharacterObject();
			if (!hero || hero->GetHealth() <= 0.f) {
				continue;
			}
			heroes.push_back(hero->GetPosition());
			health += hero->GetHealth();
			maxHealth += hero->GetMaxHealth();
		}
		if (heroes.empty()) {
			return;
		}

		// Approximate: the talk judges "doing well" by the players' health and how many creatures are
		// alive; this looks at the heroes' health alone.
		const bool doingWell = maxHealth <= 0.f || health >= 0.5f * maxHealth;
		mDirectorWave.clear();
		const auto spawns = mDirectorSpawner.Update(heroes, doingWell, mDirectorPool, mDirectorDifficulty, mDirectorRandom);
		mDirectorWave.clear();
		for (const auto& spawn : spawns) {
			const auto& object = SpawnCreature(spawn.noun, spawn.position, spawn.orientation);
			if (object) {
				// Wander and spike spawns are what DefeatAllMonsters counts (KillTally).
				mKillTally.AddSpawn(object->GetId());
			}
			if (object && mLua) {
				mLua->Trace(std::format("DIRECTOR {} {} object={} noun={}", spawn.source, spawn.point, object->GetId(),
					object->GetNoun() ? object->GetNoun()->GetName() : "-"));
			}
		}
	}

	void Instance::UpdateEncounters() {
		// The destructibles' graphics states, once the clients have them (none are made with
		// LEVEL_DESTRUCTIBLES off).
		if (mDestructibles) {
			mDestructibles->Update();
		}

		if (!mEncounters) {
			return;
		}

		// As the director's spawns: nothing more comes once the level is won or lost.
		if (mDirectorBuilt && !mLevelEnd.IsOver() && Config::GetBool(ConfigKey::CONFIG_DIRECTOR_ENCOUNTERS) &&
			Config::GetBool(ConfigKey::CONFIG_DIRECTOR_SPAWNS)) {
			mEncounters->Update();
		}

		// This is the one place DirectorState goes out after the level's start, for the hordes, the
		// boss fight and the boss's death (OnBossDead) alike. It goes out whole, the form the level's
		// start has always sent: the client overwrites only the fields it is sent, so this is the same
		// as sending the changed ones. With DIRECTOR_STATE off only the boss's death still goes (boss
		// complete and the boss id), since the client's RETURN TO SHIP waits for it.
		auto& state = mEncounters->GetDirectorState();
		const uint8_t changed = state.TakeChanges();
		uint8_t mask = DirectorStateBits::All;
		if (!Config::GetBool(ConfigKey::CONFIG_DIRECTOR_STATE)) {
			mask = (changed & DirectorStateBits::BossComplete) ? static_cast<uint8_t>(DirectorStateBits::BossComplete | DirectorStateBits::BossId) : uint8_t { 0 };
		}
		if (changed == 0 || mask == 0 || !mServer) {
			return;
		}

		const auto& fields = state.Get();
		const auto payload = EncodeDirectorState(fields, mask);
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendDirectorState(client, payload);
		}
		mLua->Trace(std::format("DIRECTORSTATE bossSpawned={} bossHorde={} captainSpawned={} bossComplete={} hordeSpawned={} bossId={} waves={}",
			fields.bossSpawned, fields.bossHorde, fields.captainSpawned, fields.bossComplete, fields.hordeSpawned,
			fields.bossId, fields.activeHordeWaves));
	}

	LevelEncounters* Instance::GetEncounters() {
		return mEncounters.get();
	}

	const DirectorStateFields& Instance::GetDirectorState() const {
		static const DirectorStateFields none {};
		return mEncounters ? mEncounters->GetDirectorState().Get() : none;
	}

	void Instance::SpawnTestEnemies(const PlayerPtr& player) {
		// A typo such as 1000 would flood the island, so it stays a handful.
		constexpr uint32_t mostTestEnemies = 12;

		const auto count = std::min(Config::GetU32(ConfigKey::CONFIG_TEST_ENEMIES_AT_SPAWN), mostTestEnemies);
		if (count == 0 || !player || player->GetId() >= mPlayerSpawnpoints.size()) {
			return;
		}

		// Only the level's specials (slots 3 to 5). Placed by hand, minions have never shown in game:
		// on 1-1 ZelemBasicRanged stayed invisible and ZelemBasicHybrid crashed the client at
		// 0x4F4146 (HANDOFF-2026-11-06-6-50PM.md). Specials placed the same way do show.
		std::vector<uint32_t> enemyNouns;
		const auto& nouns = NounDatabase::Instance();
		for (uint32_t slot = 3; slot < 6; ++slot) {
			if (const auto noun = mChainData.GetEnemyNoun(slot); nouns.Get(noun)) {
				enemyNouns.push_back(noun);
			}
		}
		if (enemyNouns.empty()) {
			return;
		}

		const auto positions = TestEnemyRing::Positions(mPlayerSpawnpoints[player->GetId()], count);
		for (size_t i = 0; i < positions.size(); ++i) {
			if (const auto& object = mObjectManager->Create(enemyNouns[i % enemyNouns.size()])) {
				object->SetPosition(positions[i]);
			}
		}
	}

	void Instance::MoveObject(const ObjectPtr& object, const Locomotion& locomotionData, MoveOrigin origin, std::string_view cause) {
		if (!object) {
			return;
		}

		// The client drops ObjectPlayerMove for the player's own hero (0x5393d0), so a move the server
		// gives a hero, such as a charge, goes as a locomotion update, which every object takes (0x539900).
		const bool serverMovesHero = object->IsPlayerControlled() && origin == MoveOrigin::Server;
		// An NPC the server walks itself: its walks and turns go through MoveWalker.
		const bool walker = object->IsNpcWalker();

		const bool held = std::find(mHeldMoves.begin(), mHeldMoves.end(), object->GetId()) != mHeldMoves.end();
		if (mLua && !held && !walker) {
			// MOVE is a player's walk; GOAL is one the server gives (for tools/ingame/probe.py): the point
			// it walks to. A walker traces its own (MoveWalker).
			const auto& goal = (locomotionData.GetGoalFlags() & 0x020) ? locomotionData.GetGoalPosition() : locomotionData.GetPartialGoalPosition();
			mLua->Trace(std::format("{} object={} goal={:.1f},{:.1f},{:.1f}", object->IsPlayerControlled() ? "MOVE" : "GOAL",
				object->GetId(), goal.x, goal.y, goal.z));
		}

		const auto goalFlags = locomotionData.GetGoalFlags();
		if (goalFlags & 0x002) {
			// The facing is a direction. With no length across the ground the object keeps its turn.
			// A walker turns in MoveWalker, without an ObjectUpdate: its clients turn it from the command.
			// Its teleport (TeleportAndFace) never gets there, and the ObjectTeleport carries the
			// orientation, so it turns here, before that goes out.
			if (const auto orientation = OrientationFromDirection(locomotionData.GetFacing())) {
				if (!walker) {
					object->SetOrientation(*orientation);
				} else if ((goalFlags & 0x020) && locomotionData.IsTeleport()) {
					object->SetOrientationSimulated(*orientation);
				}
			}
		}

		bool stop = goalFlags & 0x020;
		if (stop) {
			// A walk under way would drag a tracked walker back onto its old line on the next update.
			if (const auto& locomotion = object->GetLocomotionData()) {
				locomotion->EndWalk();
			}
			// A walker's stop is where the server walked it, and the clients' movers keep the position
			// themselves (0x9ea1a0 copies it every frame), so no ObjectUpdate carries it. Nor does a hero's
			// plain stop, INFERRED: its client has it where it walked it, and the server only where the last
			// command was sent from, so sending the server's position would move the client's hero.
			if ((walker || object->IsPlayerControlled()) && !locomotionData.IsTeleport()) {
				object->SetPositionSimulated(locomotionData.GetGoalPosition());
			} else {
				object->SetPosition(locomotionData.GetGoalPosition());
			}
			if (held) {
				// Nor may the update send it.
				object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
				return;
			}
			// Only a teleport moves the client's object (ObjectTeleport, 0x5392f0, warps it). Any other
			// stop, a death, a behavior's exit or a script's Stop, goes as ObjectPlayerMove 0x020, which
			// stops the client's walk where it has the object (0x9f8de0): teleported to the server's guess,
			// every corpse snapped across the floor. A hero's too: native nLocomotion.Stop (0xa00610 ->
			// 0xa14d70, 0xa20210) sends message 0x12, ObjectPlayerMove, and only TeleportObject and
			// TeleportAndFace send 0x10 (0xa20110). As a teleport, a teleporter's or an obelisk's or the
			// exit's Stop put the hero back where its last command was sent from (2 units at the exit).
			const bool teleport = locomotionData.IsTeleport();
			// A hero's teleport too (a pad, Blitz, the exit); its other stops are not traced, as before.
			if (mLua && (walker || teleport)) {
				const auto& at = object->GetPosition();
				mLua->Trace(std::format("{} object={} at={:.1f},{:.1f},{:.1f} cause={}", teleport ? "TELEPORT" : "STOP",
					object->GetId(), at.x, at.y, at.z, cause.empty() ? "-" : cause));
			}
			if (walker && !teleport) {
				SendWalkerCommand(object, locomotionData);
			} else {
				for (const auto& [_, client] : mServer->GetClients()) {
					if (!teleport) {
						mServer->SendObjectPlayerMove(client, object, locomotionData);
						continue;
					}
					mServer->SendObjectTeleport(client, object, object->GetPosition(), object->GetOrientation());
					if (serverMovesHero) {
						// Also ends a walk the hero was given: the update clears its target.
						mServer->SendLocomotionMove(client, object, locomotionData);
					}
				}
				if (walker) {
					// The teleport also resets the client's command to a stop (0xa14d70).
					object->GetLocomotionData()->GetSends().CommandSent({ .flags = 0x020 }, GetTime());
				}
			}
			if (const auto& locomotion = object->GetLocomotionData()) {
				locomotion->ClearTeleport();
			}
			// Sent; the update must not send it again as a teleport. A hero's stays marked: its own client
			// drops the ObjectPlayerMove unless it counts the hero busy (0x5393d0 -> 0x4dfa10), and takes
			// the update's LocomotionDataUpdate always (0x539900), whose 0x020 stops its mover where it is
			// (0x9ea1a0 -> 0x9f8de0; the goal is not used). One such update, not one here and one there.
			// INFERRED: that EA's server sent the owner that update at all. Native Stop (0xa00610 -> 0xa14d70,
			// 0xa20210) is only known to send message 0x12; whether it also marked the locomotion for
			// replication is not checked. If it did not, a late script Stop on a walking hero stops the
			// player's next walk here, where native it would have been dropped (see the plan).
			if (!object->IsPlayerControlled()) {
				object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
			}
		} else if (walker) {
			MoveWalker(object, held, true);
		} else {
			// A hero the server walks stops short by its stop distance, where the client stops it.
			const auto goal = serverMovesHero
				? StopShort(object->GetPosition(), locomotionData.GetPartialGoalPosition(), locomotionData.GetDesiredStopDistance())
				: locomotionData.GetPartialGoalPosition();
			if (serverMovesHero) {
				// Followed on the way: a charge's pass-through trigger and its closing move read where the
				// hero is. Placed on the goal at once, it hit at the start and then snapped the client ahead.
				// One that goes nowhere (a script's turn given as a move to where the hero stands) is no walk on
				// the mesh: no HNAV, and the hero's next stamp is judged as any other.
				const bool goesSomewhere = glm::length(glm::vec2(goal - object->GetPosition())) > heroArrivedTolerance;
				auto path = goesSomewhere
					? mHeroWalker->PlanServerMove(object, locomotionData.GetPartialGoalPosition(), locomotionData.GetDesiredStopDistance(),
						locomotionData.GetTargetId())
					: std::nullopt;
				if (path) {
					// Along the mesh (HERO_MESH_MOVES), not straight through what stands in the way.
					object->GetLocomotionData()->StartTrackedWalk(std::move(*path), locomotionData.GetPartialGoalPosition(),
						locomotionData.GetDesiredStopDistance());
				} else {
					object->GetLocomotionData()->StartTrackedWalk(object->GetPosition(), goal);
				}
				mHeroWalker->TrackServerMove(object, locomotionData.GetPartialGoalPosition(), locomotionData.GetDesiredStopDistance(),
					locomotionData.GetTargetId(), locomotionData.GetGoalFlags(), goesSomewhere);
				if (goesSomewhere) {
					mHeroPositionCheck->Excuse(object->GetId());
				}
			} else {
				// A player's walk: its client walks the hero and reports where it is (the partial goal
				// the ActionCommand handler set), or something else that moves itself (a drone).
				// With HERO_WALK on, HeroWalker walks the hero after this (Server::HandleActionCommand), and
				// the position bit is not raised: the owner drops an ObjectUpdate's position for its own hero
				// (0x538e40) anyway.
				if (!HeroWalker::Enabled() || !object->IsPlayerControlled()) {
					object->GetLocomotionData()->StartWalk(object->GetPosition(), goal, object->GetWalkSpeed());
					object->SetPosition(goal);
				}
			}
			// Anything a player doesn't steer also gets its goal in a locomotion update, as Darkspin
			// sends every pet follow and mob pursuit. Without it the client walked a pet to the
			// goal it had never been given (0,0,0), up the level and away from Sage.
			const bool steered = object->IsPlayerControlled();
			for (const auto& [_, client] : mServer->GetClients()) {
				if (held) {
					break;
				}
				if (serverMovesHero) {
					mServer->SendLocomotionMove(client, object, locomotionData);
					continue;
				}
				if (origin == MoveOrigin::Player) {
					// Not back to the player who walked: the client drops it for its own hero unless
					// busy (0x5393d0), and then it put back an earlier walk's goal mid-attack.
					const auto& player = client->GetPlayer();
					if (player && player->GetDeployedCharacterObject() == object) {
						continue;
					}
				}
				mServer->SendObjectPlayerMove(client, object, locomotionData);
				if (!steered) {
					// The point it walks to: the client (0x539810) writes it as the partial goal and
					// walks every creature but the player's own there each tick (0x9ea4e5).
					mServer->SendLocomotionDataUnreliableUpdate(client, object, goal);
				} else if (goalFlags & (0x001 | 0x400)) {
					// Another player's hero walks there too: other clients walk every creature but their
					// own hero to its partial goal (0x9ea1a0), and were never sent one, so they held it at
					// an old point. The server does not walk heroes, so the point is the move's goal, where
					// the hero's own client walks it.
					mServer->SendLocomotionDataUnreliableUpdate(client, object, locomotionData.GetGoalPosition());
				}
			}
			// Sent; the update must not send the whole locomotion block on top of it.
			object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
		}
	}

	void Instance::MoveWalker(const ObjectPtr& object, bool held, bool asked) {
		auto& locomotion = *object->GetLocomotionData();
		auto& sends = locomotion.GetSends();
		const auto now = GetTime();
		const auto flags = locomotion.GetGoalFlags();
		const auto command = locomotion.GetCommand();
		// A redirect or a turn from a Lua thread comes between two updates: the walk under way goes on to
		// now first, or each one dropped up to 50 ms of the walk its clients walk.
		locomotion.CatchUpWalk();

		if (IsWalkFlags(flags)) {
			// The server walks it, from where it is now, at its speed each update; it is not put on its
			// goal (on its goal at once, it cast and was hit up to 20 units from where its client had it).
			// It walks the navmesh's corners, as the clients' movers do, and stops short by its stop
			// distance, where the retail server's own mover stopped it: the clients walk a remote creature
			// right onto its partial goal (their stop distance is max(desired - |+0x160 - +0x154|, 0), and
			// +0x160 is never sent), so the partial goals stop short with it. A follow (SetGoalObjectEx)
			// walks to the object, its distance short.
			const auto from = locomotion.GetWalkStart();
			const bool follow = flags & 0x400;
			const bool underWay = PlanWalkerWalk(object, follow ? locomotion.GetGoalPosition() : locomotion.GetPartialGoalPosition(),
				locomotion.GetDesiredStopDistance());
			const auto& end = locomotion.GetWalkEnd();
			object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
			if (held) {
				return;
			}
			if (mLua) {
				// redirect: a walk was under way, and this one takes over from it (a pursuit's resend).
				mLua->Trace(std::format("GOAL object={} goal={:.1f},{:.1f},{:.1f} from={:.2f},{:.2f},{:.2f} redirect={}", object->GetId(),
					end.x, end.y, end.z, from.x, from.y, from.z, underWay ? 1 : 0));
			}

			// One whole command per walk; while it goes on, only its partial goal (UpdateWalkers).
			if (sends.NeedsCommand(command, underWay)) {
				SendWalkerCommand(object, locomotion);
				// At once: the command does not move the partial goal (0x5393d0), and the client walks to
				// the old one until it hears a new one.
				SendPartialGoal(object, locomotion.GetPointAhead());
			}
			return;
		}

		// A turn (0x042 TurnToFace, 0x102 TurnToFaceTargetObject), a push (0x008) or anything else that
		// does not walk: the walk ends where the server has it.
		locomotion.EndWalk();
		if (held) {
			object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
			return;
		}
		if (flags & (0x002 | 0x100)) {
			// The server turns it too, as the clients do (0x9e6400): toward the facing it was given.
			if (const auto orientation = OrientationFromDirection(locomotion.GetFacing())) {
				object->SetOrientationSimulated(*orientation);
			}

			// A turn that says nothing new is not sent again; a push always is.
			switch (sends.CheckTurn(command, asked, now)) {
				case WalkSends::Turn::Repeat:
					object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
					return;

				case WalkSends::Turn::Later:
					// Left marked: the next update tries again.
					return;

				case WalkSends::Turn::Send:
				default:
					break;
			}
		}

		SendWalkerCommand(object, locomotion);
		// A command without 0x020 walks the client's creature to its partial goal every frame (0x9ea1a0),
		// so it must be where the server has it, not ahead on the walk that ended; in the air, where it
		// lands, as the client walks it only after the jump.
		const auto standing = locomotion.GetWalkStart();
		if (sends.PartialDiffers(standing)) {
			SendPartialGoal(object, standing);
		}
		object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
	}

	bool Instance::PlanWalkerWalk(const ObjectPtr& object, const glm::vec3& goal, float stop) {
		auto& locomotion = *object->GetLocomotionData();
		const bool underWay = locomotion.IsWalking();
		// Asked again for the walk it is on (a behavior that asks every update, a goal that hardly
		// moved): the corners from here are the ones it already walks, so no new search.
		if (underWay && locomotion.IsWalkingTo(goal, stop)) {
			return true;
		}

		const auto* mesh = GetNavMesh();
		// In the air it walks from where it lands (the client walks only after the jump, 0x9e9a30).
		const auto from = locomotion.GetWalkStart();
		auto plan = PlanWalk(mesh, object->GetFootprintRadius(), from, goal, stop);
		// A closed horde door stops it a footprint short (NPC_DOOR_CUT). INFERRED: that a closed door held NPCs
		// on the native server; the server walks NPCs itself, and the door's collision is only on the client.
		bool cut = false;
		if (mEncounters && Config::GetBool(ConfigKey::CONFIG_NPC_DOOR_CUT)) {
			// One that stands well inside a door's box (in the doorway when it closed) walks out by its path:
			// held there, a wave's mob never entered the arena.
			cut = CutPathAtBoxes(plan.points, mEncounters->GetClosedDoorBoxes(), object->GetFootprintRadius(), npcDoorReleaseDepth);
		}
		const float length = NavMesh::PathLength(plan.points);
		const size_t points = plan.points.size();
		const auto route = plan.route;
		locomotion.StartTrackedWalk(std::move(plan.points), goal, stop);
		if (mLua && mesh) {
			// How the walk was planned; a route other than mesh is the straight line (docs/sync.md).
			const auto& end = locomotion.GetWalkEnd();
			mLua->Trace(std::format("NAV object={} route={} layer={} points={} length={:.2f} straight={:.2f} goalOff={:.2f} cut={}",
				object->GetId(), WalkRouteName(route), plan.layer, points, length,
				glm::length(glm::vec2(end.x - from.x, end.y - from.y)), plan.goalOffMesh, cut ? 1 : 0));
		}
		return underWay;
	}

	void Instance::SendWalkerCommand(const ObjectPtr& object, const Locomotion& locomotion) {
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectPlayerMove(client, object, locomotion);
		}
		if (mLua) {
			// One line per ObjectPlayerMove, so the trace shows how often each walker got one.
			const auto& goal = locomotion.GetGoalPosition();
			const auto& facing = locomotion.GetFacing();
			mLua->Trace(std::format("COMMAND object={} flags={:#05x} goal={:.2f},{:.2f},{:.2f} facing={:.2f},{:.2f} target={} stop={:.2f}",
				object->GetId(), locomotion.GetGoalFlags(), goal.x, goal.y, goal.z, facing.x, facing.y, locomotion.GetTargetId(),
				locomotion.GetDesiredStopDistance()));
		}
		object->GetLocomotionData()->GetSends().CommandSent(locomotion.GetCommand(), GetTime());
	}

	void Instance::SendPartialGoal(const ObjectPtr& object, const glm::vec3& point) {
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendLocomotionDataUnreliableUpdate(client, object, point);
		}
		object->GetLocomotionData()->GetSends().PartialSent(point, GetTime());
		if (mLua) {
			mLua->Trace(std::format("PARTIAL object={} at={:.2f},{:.2f},{:.2f} speed={:.2f}", object->GetId(),
				point.x, point.y, point.z, object->GetLocomotionData()->GetWalkSpeedNow()));
		}
	}

	void Instance::UpdateWalkers() {
		// A walk after an object is planned again once the object moved this far from its goal.
		constexpr float replanDistance = 0.5f;

		const auto now = GetTime();
		for (const auto& object : mObjectManager->GetActiveObjects()) {
			if (!object->IsNpcWalker() || !object->IsCreated() || object->IsMarkedForDeletion()) {
				continue;
			}

			auto& locomotion = *object->GetLocomotionData();
			auto& sends = locomotion.GetSends();
			// A jump or slide came down. The clients' movers go back to the command they had before it
			// (ObjectJump 0x5390f0 leaves it), which walks them to their partial goal every frame, so that
			// must be where it landed: the retail server streamed its stopped mover's position there
			// (0x9f97a0 -> 0x9f95c0). A walk asked for in the air has its own partial goals.
			if (locomotion.TakeLanding() && !locomotion.IsWalking() && sends.PartialDiffers(object->GetPosition())) {
				SendPartialGoal(object, object->GetPosition());
			}
			if (!sends.IsWalkCommand()) {
				continue;
			}

			// A walk after an object (a follow, MoveToObject), not one that only faces it (0x100), keeps
			// after it while it goes on: the retail server's mover planned to the object every frame
			// (0x9ea1a0, a target id without 0x100). Here every 0.2-0.3 s, as its re-plan timer for a
			// goal, and only once the object moved from the goal. The clients were told this kind of
			// walk already, so only the partial goal follows (no ObjectPlayerMove).
			const auto flags = locomotion.GetGoalFlags();
			if (locomotion.IsWalking() && locomotion.GetTargetId() != 0 && IsWalkFlags(flags) && !(flags & 0x100) &&
				locomotion.TakeReplan(now)) {
				const auto target = mObjectManager->Get(locomotion.GetTargetId());
				if (target && !target->IsMarkedForDeletion() &&
					glm::length(glm::vec2(target->GetPosition() - locomotion.GetWalkGoal())) >= replanDistance) {
					const auto from = locomotion.GetWalkStart();
					locomotion.KeepAfterTarget(target->GetPosition());
					PlanWalkerWalk(object, target->GetPosition(), locomotion.GetWalkStop());
					if (mLua) {
						const auto& end = locomotion.GetWalkEnd();
						mLua->Trace(std::format("GOAL object={} goal={:.1f},{:.1f},{:.1f} from={:.2f},{:.2f},{:.2f} redirect=1 after={}",
							object->GetId(), end.x, end.y, end.z, from.x, from.y, from.z, target->GetId()));
					}
				}
			}

			// While the walk goes on, the point ahead of the walker; once it ended, where it stands, once:
			// the walk's end when it arrived, and still right when something else moved it. The traced
			// speed is the one the walk moves at (0 while held), as the client walks it.
			const bool walking = locomotion.IsWalking();
			if (mLua && locomotion.TakePositionTrace(now, walking)) {
				const auto& at = object->GetPosition();
				mLua->Trace(std::format("POS object={} at={:.2f},{:.2f},{:.2f} speed={:.2f} left={:.2f}", object->GetId(),
					at.x, at.y, at.z, locomotion.GetWalkSpeedNow(), locomotion.GetWalkDistanceLeft()));
			}
			const auto point = walking ? locomotion.GetPointAhead() : object->GetPosition();
			const bool end = !walking || glm::distance(point, locomotion.GetWalkEnd()) < 0.01f;
			if (sends.ShouldSendPartial(point, object->GetPosition(), end, now)) {
				SendPartialGoal(object, point);
			}
		}
	}

	void Instance::HoldMoves(uint32_t objectId) {
		mHeldMoves.push_back(objectId);
	}

	void Instance::ReleaseMoves(uint32_t objectId) {
		if (const auto it = std::find(mHeldMoves.begin(), mHeldMoves.end(), objectId); it != mHeldMoves.end()) {
			mHeldMoves.erase(it);
		}
	}

	void Instance::SendObjectJump(const ObjectPtr& object, const JumpArc& arc, const glm::vec3& facing, float speed, float minHeight, float maxHeight, float rangeToHitMaxHeight) {
		if (!object || !mServer) {
			return;
		}
		mHeroPositionCheck->Excuse(object->GetId());

		if (mLua) {
			const auto& from = arc.GetStart();
			const auto& to = arc.GetDestination();
			mLua->Trace(std::format("JUMP object={} from={:.1f},{:.1f},{:.1f} to={:.1f},{:.1f},{:.1f} seconds={:.2f} height={:.1f}",
				object->GetId(), from.x, from.y, from.z, to.x, to.y, to.z, arc.GetDuration(), arc.GetHeight()));
		}

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectJump(client, object, arc.GetDestination(), facing, speed, minHeight, maxHeight, rangeToHitMaxHeight);
		}
		if (object->IsNpcWalker()) {
			// The jump replaced the walk (Locomotion::Jump ends it), so no partial goal of that walk goes
			// out during it: one did, the cut walk's end. Recorded as the jump's flag (0x004, as the
			// retail jump 0xa15240 set it), though ObjectJump leaves the client's command as it was; the
			// landing spot follows the landing (UpdateWalkers), and a walk after it is a new command.
			object->GetLocomotionData()->GetSends().CommandSent({ .flags = 0x004 }, GetTime());
		}
	}

	Instance::CastAnswer Instance::PayForCast(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t unscriptedCooldownMs) {
		const auto& ability = mLua->GetAbility(abilityId);
		if (!object || !ability) {
			return { object != nullptr, unscriptedCooldownMs };
		}

		CastPayment payment(*object, *ability, abilityId, rank);
		const auto& cost = payment.GetCost();
		if (!payment.CanPay()) {
			mLua->Trace(std::format("REFUSED ability={} object={} mana={:.0f}/{:.0f} cooling={}",
				abilityId, object->GetId(), object->GetMana(), cost.mana, object->HasCooldown(abilityId)));
			return { false, 0, object->HasCooldown(abilityId) && object->GetMana() >= cost.mana };
		}

		// A manual ability pays when its script calls PayCooldownAndMana, at its hit. The reply still
		// carries its cooldown: the client takes the reply's end as the end of the action and asks
		// again from then on while the button is held. Sent as now, a held basic attack (BeastSmash,
		// paid at 0.33 s) was asked for again 0.19 s in, and the second swing cut the first short.
		if (cost.manual) {
			// Its cooldown starts only at that hit, so until then a held button's next request found
			// none running and started a second swing over the first. One swing at a time.
			if (mLua->HasUnpaidCast(object->GetId(), abilityId)) {
				mLua->Trace(std::format("REFUSED ability={} object={} busy=unpaid cast", abilityId, object->GetId()));
				return { false, 0, true, true };
			}
			return { true, cost.cooldownMs, false, true };
		}

		const auto duration = payment.Pay().Duration();
		mLua->Trace(std::format("PAID ability={} object={} mana={:.0f} cooldown={}", abilityId, object->GetId(), cost.mana, duration));
		return { true, duration };
	}

	bool Instance::IsCastReady(const ObjectPtr& object, uint32_t abilityId, int32_t rank) const {
		const auto& ability = mLua->GetAbility(abilityId);
		if (!object || !ability) {
			return object != nullptr;
		}

		CastPayment payment(*object, *ability, abilityId, rank);
		if (!payment.CanPay()) {
			return false;
		}
		return !(payment.GetCost().manual && mLua->HasUnpaidCast(object->GetId(), abilityId));
	}

	bool Instance::PursueBeforeCast(const ObjectPtr& object, RakNet::CombatData& combatData, uint8_t sync, uint32_t index) {
		const auto& ability = mLua->GetAbility(combatData.abilityId);
		if (!object || !ability) {
			return false;
		}

		CastPursuit::Cast cast;
		cast.casterId = object->GetId();
		cast.abilityId = combatData.abilityId;
		cast.targetId = combatData.targetId;
		cast.sync = sync;
		cast.index = index;
		cast.rank = combatData.abilityRank;
		cast.shouldPursue = ability->ShouldPursue();
		if (cast.shouldPursue && cast.targetId != 0) {
			if (const auto& target = mObjectManager->Get(cast.targetId)) {
				cast.range = ability->GetRange(combatData.abilityRank);
				cast.gap = glm::distance(object->GetPosition(), target->GetPosition()) -
					object->GetFootprintRadius() - target->GetFootprintRadius();
				TraceReach(object, target, cast.abilityId, cast.range);
			}
		}

		const auto answer = mCastPursuit.Decide(cast, GetTime());
		const bool pursue = answer.decision == CastPursuit::Decision::Pursue;
		if (!pursue && answer.targetId != combatData.targetId) {
			mLua->Trace(std::format("ARRIVED ability={} object={} target={} (the retry came with {})",
				cast.abilityId, cast.casterId, answer.targetId, combatData.targetId));
			combatData.targetId = answer.targetId;
		}
		if (pursue) {
			mLua->Trace(std::format("PURSUE ability={} object={} target={} gap={:.1f} range={:.1f}",
				cast.abilityId, cast.casterId, cast.targetId, cast.gap, cast.range));
		}
		return pursue;
	}

	void Instance::TraceReach(const ObjectPtr& caster, const ObjectPtr& target, uint32_t abilityId, float range) const {
		if (mLua && caster && target) {
			const float gap = glm::distance(caster->GetPosition(), target->GetPosition()) -
				caster->GetFootprintRadius() - target->GetFootprintRadius();
			// The footprints too: not every creature gets a SPAWN and FOOTPRINT line (a level's mobs).
			mLua->Trace(std::format("REACH ability={} object={} target={} range={:.2f} gap={:.2f} radius={:.2f} target_radius={:.2f}",
				abilityId, caster->GetId(), target->GetId(), range, gap, caster->GetFootprintRadius(), target->GetFootprintRadius()));
		}
	}

	void Instance::TraceFootprint(const ObjectPtr& object) const {
		if (mLua && object) {
			mLua->Trace(std::format("FOOTPRINT object={} radius={:.2f}", object->GetId(), object->GetFootprintRadius()));
		}
	}

	ObjectPtr Instance::SpawnCreature(uint32_t nounId, const glm::vec3& position, const glm::quat& orientation) {
		const auto& object = mObjectManager->Create(nounId);
		if (!object) {
			mLua->Trace(std::format("SPAWN failed noun={:#010x}", nounId));
			return nullptr;
		}

		object->SetPosition(position);
		object->SetOrientation(orientation);
		// The client is told once the script that made it has set its owner and team (SendPendingCreates):
		// sent at once, Sage's saplings came to the client on team 0 and the hero could hit them.
		mPendingCreates.push_back(object);
		mLua->Trace(std::format("SPAWN object={} noun={} at={:.1f},{:.1f},{:.1f} by script", object->GetId(),
			object->GetNoun() ? object->GetNoun()->GetName() : "-", position.x, position.y, position.z));
		TraceFootprint(object);
		return object;
	}

	void Instance::SendPendingCreates() {
		auto pending = std::move(mPendingCreates);
		mPendingCreates.clear();
		for (const auto& object : pending) {
			if (!object || object->IsMarkedForDeletion() || !SendObjectCreate(object)) {
				continue;
			}
			// The create sets no movement goal on the client. Darkspin follows a pet's create with a
			// stop at its spot (zone/companion/raknet103/create.go).
			if (object->HasLocomotionData()) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->Stop();
				if (object->IsNpcWalker()) {
					SendWalkerCommand(object, *locomotion);
					// Sent; the update must not send it again.
					object->SetFlags(object->GetFlags() & ~Object::UpdateLocomotion);
				} else {
					for (const auto& [_, client] : mServer->GetClients()) {
						mServer->SendObjectPlayerMove(client, object, *locomotion);
					}
				}
			}
		}
	}

	bool Instance::UseAbility(const ObjectPtr& object, const RakNet::CombatData& combatData, const std::optional<HeroAction::CastRequest>& request) {
		if (!object) {
			return false;
		}

		const auto& ability = mLua->GetAbility(combatData.abilityId);
		if (!ability) {
			return false;
		}

		// Raised before the script runs, so a cast that stealths its caster is not broken by its own
		// event (modifier_stealth leaves stealth on the first UsedAbility it hears).
		ReportCastStarted(object->GetId(), *ability);

		const auto target = mObjectManager->Get(combatData.targetId);
		FaceCast(object, target, combatData.cursorPosition);

		// ability:tick(object, target, cursorPosition, rank, request)
		return ability->Tick(object, target, combatData.cursorPosition, combatData.abilityRank, request);
	}

	void Instance::ReleaseHeroRequest(uint32_t objectId, uint8_t sync, const std::string& cause) {
		const auto object = mObjectManager ? mObjectManager->Get(objectId) : nullptr;
		if (!mServer || !object || !object->IsPlayerControlled()) {
			return;
		}
		const auto client = mServer->GetClient(object->GetPlayerIndex());
		if (!client) {
			return;
		}
		mServer->ReleaseHeroRequest(client, objectId, sync, cause);
	}

	void Instance::EndUnpaidRequest(uint32_t objectId, uint32_t abilityId, int32_t rank) {
		const auto object = mObjectManager ? mObjectManager->Get(objectId) : nullptr;
		const auto ability = mLua->GetAbility(abilityId);
		if (!object || !ability || !CastPayment(*object, *ability, abilityId, rank).GetCost().manual) {
			return;
		}

		// The reply said the cooldown ends at the start + the hit + the cooldown, and only the CooldownUpdate
		// that PayCooldownAndMana sends at the hit replaces that entry (0x4d6320). A stun or a swap that
		// cancels the cast before its hit, an error, or a Targeted swing whose target is no longer hostile
		// at the hit (template_ability_melee returns before paying) leave it: the client then refused basics
		// while more than 250 ms of a cooldown the server never started was left (0x4df1f0 -> 0x4deb10).
		// Sent as the start with no length, 0x4d6320 sets the entry's end to its start: nothing left.
		// Anything that did start one is sent as it is.
		const auto now = GetTime();
		const auto span = object->GetCooldowns().Get(abilityId);
		if (span && span->end > now) {
			SendCooldownUpdate(object, abilityId, span->start, span->Duration());
		} else {
			SendCooldownUpdate(object, abilityId, now, 0);
		}
		mLua->Trace(std::format("ACTION unpaid object={} ability={} cooldown=+{}", objectId, abilityId,
			span && span->end > now ? span->end - now : 0));
	}

	void Instance::ObservePacketBytes(std::function<void(uint8_t packetId, const std::vector<uint8_t>& bytes)> observer) {
		if (mServer) {
			mServer->mPacketBytesObserver = std::move(observer);
		}
	}

	void Instance::ObservePacketReliability(std::function<void(uint8_t packetId, const std::vector<uint8_t>& bytes, bool reliable)> observer) {
		if (mServer) {
			mServer->mPacketReliabilityObserver = std::move(observer);
		}
	}

	void Instance::DriveActionCommand(const ObjectPtr& hero, const RakNet::ActionCommandData& command, uint32_t abilityId) {
		if (!mServer || !hero || mServer->GetClients().empty()) {
			return;
		}
		mServer->HandleActionCommand(mServer->GetClients().begin()->second, hero, command, abilityId);
	}

	void Instance::UpdateHeldRequests() {
		if (mServer) {
			mServer->UpdatePendingBasicAttacks();
		}
	}

	void Instance::FaceCast(const ObjectPtr& caster, const ObjectPtr& target, const glm::vec3& cursor) {
		// The game's basic attacks never turn their caster (no TurnToFace), so the engine did: a hero
		// shooting while it faced away sent the shot off at an angle. Turned as Darkspin's attack pose
		// does, toward the target, else the cursor; a cast that moves the hero replaces it at once.
		if (!caster->IsPlayerControlled() || !caster->HasLocomotionData()) {
			return;
		}

		const auto point = target ? target->GetPosition() : cursor;
		const auto offset = point - caster->GetPosition();
		if (glm::length(glm::vec2(offset)) < 0.5f) {
			return;
		}
		const auto& locomotion = caster->GetLocomotionData();
		locomotion->SetFacing(point);

		// At once, in the same batch as the reply that went just before (Server::AnswerAbilityRequest):
		// left for the next update, the pose came up to 50 ms after the client had started the swing and
		// turned the hero back to where it stood (the client takes it for its own hero, 0x539900). A
		// teleport still to go out is left to the update, which sends that.
		if (mServer && !locomotion->IsTeleport()) {
			for (const auto& [_, client] : mServer->GetClients()) {
				mServer->SendLocomotionMove(client, caster, *locomotion);
			}
			caster->SetFlags(caster->GetFlags() & ~Object::UpdateLocomotion);
		}
	}

	void Instance::WeaponAttack(const ObjectPtr& attacker, uint32_t targetId, uint32_t abilityId, const std::tuple<float, float>& damageRange) {
		// For abilities with no script: apply weapon damage directly.
		const auto target = mObjectManager->Get(targetId);
		if (!attacker || !target || target == attacker || target->IsMarkedForDeletion() || !target->HasCombatantData() || target->GetHealth() <= 0) {
			return;
		}

		CombatEvent combatEvent;
		combatEvent.mTargetId = target->GetId();
		combatEvent.mSourceId = attacker->GetId();
		combatEvent.mAbilityId = abilityId;

		const auto offset = target->GetPosition() - attacker->GetPosition();
		if (glm::length(offset) > 0.f) {
			combatEvent.mDirection = glm::normalize(offset);
		}

		const auto range = ScaleForAttacker(*this, attacker.get(), nullptr, damageRange, DamageType::Life, DamageSource::Physical, 0.f, Descriptors::IsBasic);
		const float healthBefore = target->GetHealth();
		const auto result = target->TakeDamage(
			nullptr, range, DamageType::Life, DamageSource::Physical, 0.f, Descriptors::IsBasic, 1.f, combatEvent.mDirection
		);
		const float damage = result.damage;

		combatEvent.mDeltaHealth = damage;
		// The health it lost, in whole points, as the native heal counts it (see LuaFunction::Object::TakeDamage).
		combatEvent.mIntegerHpChange = static_cast<int32_t>(healthBefore) - static_cast<int32_t>(target->GetHealth());
		combatEvent.mFlags = CombatFlagsFor(result, target->GetHealth() <= 0);
		SendCombatEvent(combatEvent);

		DamageReport hit;
		hit.victim = target->GetId();
		hit.attacker = attacker->GetId();
		hit.amount = damage;
		hit.descriptors = static_cast<uint32_t>(Descriptors::IsBasic);
		hit.damageType = static_cast<uint32_t>(DamageType::Life);
		hit.damageSource = static_cast<uint32_t>(DamageSource::Physical);
		hit.ability = abilityId;
		ReportDamage(hit);
	}

	void Instance::SwapCharacter(const PlayerPtr& player, uint32_t creatureIndex) {
		if (!player) {
			return;
		}

		// TODO: proper functions for these things
		const auto outgoing = player->GetDeployedCharacterObject();
		if (!player->SwapCharacter(creatureIndex)) {
			return;
		}
		// Caught up before the incoming hero takes its place (a no-op after the swap command's own end).
		mHeroWalker->End(outgoing, "swap");

		// A hero that leaves the field hears PlayerSwap (the Field Medic buff ends on it; no client or
		// script code raises it, so it was the server's), then stops what it was casting, so a
		// channel's changes come off.
		const auto incoming = player->GetDeployedCharacterObject();
		if (outgoing && outgoing != incoming) {
			if (mActionEvents) {
				mActionEvents->PlayerSwap(outgoing->GetId());
			}
			CancelAction(player, outgoing);

			// Its summons leave with it. No script keeps or hands them on (the beast's BeastPetTracker
			// does not listen for PlayerSwap), and Darkspin's hero switch stops the beast pet, the hero
			// summons, Fire Tempest and the Field Medic drone. Left, Savage's ally stood there with
			// its owner gone from the field and stopped doing anything.
			// A pet made by a modifier (Char's Elemental Guardian) ends with that modifier instead, as
			// Darkspin's stopFireTempestActive does: its Deactivate plays PlasmaTempestPetBeamOut, which
			// deletes the pet. Deleting only the pet left the 300 s modifier on the hero, so the next
			// cast stacked onto it and summoned nothing.
			for (const auto& summon : mObjectManager->GetObjectsOfOwner(outgoing->GetId())) {
				const auto modifier = summon->GetSpawnModifier();
				if (modifier && GetModifiers().IsRunning(modifier)) {
					GetModifiers().MarkForDelete(modifier);
				} else {
					summon->MarkForDeletion();
				}
			}

			// Everything on it ends now, its passive too, while the client still shows it: ended on the
			// next update, the Deactivates' effect removals reached a hidden hero, and on its return
			// its passive's fire rocks and the Plasma Wreath's bubble stayed for good. Darkspin's
			// hero switch also ends the hero's buffs, Plasma Wreath and the enemies' statuses on it.
			GetModifiers().EndAll(outgoing->GetId());

			// The incoming hero takes the outgoing one's place, and the outgoing one leaves the world,
			// before the deploy (Darkspin's hero switch: hide, teleport, show, deploy). Left out, every
			// hero swapped away stayed standing where it was.
			if (incoming) {
				incoming->SetPosition(outgoing->GetPosition());
				incoming->SetOrientation(outgoing->GetOrientation());
				mHeroPositionCheck->Excuse(incoming->GetId());
				outgoing->SetVisible(false);
				outgoing->SetInSquadReserve(true);
				incoming->SetVisible(true);
				incoming->SetInSquadReserve(false);
				StartPassive(incoming);

				// A fallen hero's body does not beam out (INFERRED: the original's swap, RecallModifier,
				// plays the beam-out on a living hero; a dead one's new hero is deployed where it fell,
				// DeployNextCreature 0xa04610). It leaves the world as a reserve hero does.
				if (outgoing->GetHealth() > 0 || !Config::GetBool(ConfigKey::CONFIG_SQUAD_DEATH)) {
					SendServerEvent(HeroDeploy::BeamOut(*outgoing));
				} else if (mLua) {
					mLua->Trace(std::format("DEAD-SWAP player={} from={} to={}", player->GetId(), outgoing->GetId(), incoming->GetId()));
				}
				SendObjectUpdate(outgoing);
				for (const auto& [_, client] : mServer->GetClients()) {
					mServer->SendObjectTeleport(client, incoming, incoming->GetPosition(), incoming->GetOrientation());
				}
				SendObjectUpdate(incoming);
			}
		}

		// set player current creature
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendPlayerCharacterDeploy(client, player, creatureIndex);
		}

		// The incoming hero then beams in through the game's own deploy script.
		if (incoming && outgoing != incoming && mLua && mScriptsReady) {
			HeroDeploy(*mLua).Start(incoming, HeroDeploy::Arrival::Swap);
		}

		SendLabsPlayerUpdate(player);
	}

	uint32_t Instance::GetInteractionAbility(const ObjectPtr& hero, uint32_t objectId) const {
		const auto& object = mObjectManager->Get(objectId);
		if (!object || object->IsMarkedForDeletion()) {
			return 0;
		}

		// An interactable whose ability the server has runs it, as the game does: the hero is its agent
		// and the object its target. The obelisks' abilities raise TouchedObelisk and
		// TouchedHealthObelisk for the objectives, count their own use and drop their loot.
		// Loot and crystals keep the server's own pickup (InteractWithObject). There is no ability before
		// the scripts are loaded (OnPlayerStart, or the checks' own load).
		const auto& interactableData = object->GetInteractableData();
		const auto nounType = object->GetNoun() ? object->GetNoun()->GetType() : NounType::None;
		const bool pickup = nounType == NounType::Loot || nounType == NounType::Crystal;
		// A resurrect orb runs its PickUpResurrectOrb with the orb drops, objectives or not.
		const bool orb = nounType == NounType::ResurrectOrb && OrbDropsOn();
		if (!interactableData || pickup || !hero || hero->GetHealth() <= 0 || !mLua ||
			(!orb && !Config::GetBool(ConfigKey::CONFIG_LEVEL_OBJECTIVES))) {
			return 0;
		}
		const auto& ability = mLua->GetAbility(interactableData->GetAbility());
		return ability ? ability->GetId() : 0;
	}

	void Instance::InteractWithObject(const PlayerPtr& player, const ObjectPtr& hero, uint32_t objectId,
		const std::optional<HeroAction::CastRequest>& request) {
		if (!player) {
			return;
		}

		const auto& object = mObjectManager->Get(objectId);
		if (!object || object->IsMarkedForDeletion()) {
			return;
		}

		if (const auto abilityId = GetInteractionAbility(hero, objectId)) {
			RakNet::CombatData cast {};
			cast.abilityId = abilityId;
			cast.abilityRank = 1;
			cast.targetId = object->GetId();
			cast.cursorPosition = object->GetPosition();
			cast.targetPosition = object->GetPosition();
			mLua->Trace(std::format("INTERACT object={} with={} ability={}", hero->GetId(), object->GetId(), mLua->GetAbility(abilityId)->GetName()));
			UseAbility(hero, cast, request);
			return;
		}

		const auto& interactableData = object->GetInteractableData();
		if (interactableData) {
			interactableData->SetTimesUsed(interactableData->GetTimesUsed() + 1);
		}

		const auto& noun = object->GetNoun();
		if (noun) {
			switch (noun->GetType()) {
				case NounType::Loot:
					PickupLoot(player, object);
					break;

				case NounType::Crystal:
					PickupCatalyst(player, object);
					break;

				default:
					const auto& characterObject = player->GetDeployedCharacterObject();
					DropLoot(characterObject, characterObject, utils::enum_helper<DropType>::bor(DropType::Catalysts, DropType::Orbs));
					break;
			}
		} else {
			const auto& characterObject = player->GetDeployedCharacterObject();
			DropLoot(characterObject, characterObject, utils::enum_helper<DropType>::bor(DropType::Catalysts, DropType::Orbs));
		}
	}

	std::optional<CastPursuit::Chase> Instance::FindChase(uint32_t objectId, uint8_t sync) const {
		return mCastPursuit.Find(objectId, sync, GetTime());
	}

	void Instance::EndChaseByMove(uint32_t objectId) {
		mCastPursuit.EndByMove(objectId);
	}

	void Instance::ForgetChase(uint32_t objectId, std::optional<uint8_t> sync) {
		if (sync) {
			mCastPursuit.Forget(objectId, *sync);
		} else {
			mCastPursuit.Forget(objectId);
		}
	}

	void Instance::CancelAction(const PlayerPtr& player, const ObjectPtr& object) {
		// TODO: Change this to not force lua updates
		if (!player || !object) {
			return;
		}

		// A cancelled chase: the same cast later is a new one, not the arrival.
		mCastPursuit.Forget(object->GetId());

		auto luaThread = object->GetLuaThread();
		if (!luaThread) {
			// No active action
			return;
		}

		mLua->CancelThread(luaThread);
		/*
		sol::table privateTable = mLua->GetPrivateTable(object->GetId());
		if (privateTable == sol::nil) {
			return;
		}

		if (sol::object action = privateTable["CURRENT_ACTION"]; action.is<uint32_t>()) {
			CancelTask(action.as<uint32_t>());
			privateTable["CURRENT_ACTION"] = sol::nil;
		}
		*/
	}

	void Instance::DropLoot(const PlayerPtr& player, uint64_t lootInstanceId) {
		if (!player) {
			return;
		}

		const auto& user = player->GetUser();
		if (!user) {
			return;
		}

		// get temporary part and drop
	}

	void Instance::DropLoot() {
		constexpr std::array<std::string_view, 4> dropRarityNouns {
			"loot_container_white.Noun",
			"loot_container_green.Noun",
			"loot_drop.noun",
			"loot_container_purple.Noun"
		};

		const auto& clients = mServer->GetClients();
		if (clients.empty()) {
			return;
		}

		auto firstClient = clients.begin()->second;
		auto player = firstClient->GetPlayer();
		auto characterObject = player->GetCharacterObject(1);

		auto position = characterObject->GetPosition();

		static uint64_t lootId = 0;
		for (uint32_t i = 0; i < 4; ++i) {
			auto part = SporeNet::Part(i);
			part.SetRarity(SporeNet::StoredRarity(i));

			//
			auto containerType = static_cast<int32_t>(SporeNet::ClientRarity(part.GetRarity()));
			if (containerType >= dropRarityNouns.size()) {
				containerType = 0;
			}

			auto object = mObjectManager->Create(utils::hash_id(dropRarityNouns[containerType]));
			object->SetPosition(position);
			object->SetInteractableState(0);
			
			const auto& lootData = object->CreateLootData();
			lootData->SetId(++lootId);
			lootData->SetInstanceId(lootId);
			lootData->SetPart(part);

			const auto& interactableData = object->CreateInteractableData();
			interactableData->SetUsesAllowed(1);
			interactableData->SetTimesUsed(0);
			interactableData->SetAbility(utils::hash_id("PickUpLoot"));

			if (SendObjectCreate(object)) {
				for (const auto& [_, client] : clients) {
					mServer->SendLootDataUpdate(client, object, *lootData);
					mServer->SendInteractableDataUpdate(client, object, *interactableData);
				}
			}

			mObjects.push_back(std::move(object));
			position.x += 5;
		}
	}

	void Instance::DropLoot(const ObjectPtr& object, const ObjectPtr& targetObject, DropType dropType) {
		if (!object || !targetObject) {
			return;
		}

		const auto& interactableData = object->GetInteractableData();
		if (interactableData) {

		}

		const auto& position = object->GetPosition(); // client uses "GetClosestPosition" but no way in hell im implementing that.
		const auto& footprintRadius = object->GetFootprintRadius();
		if (utils::enum_helper<DropType>::test(dropType, DropType::Orbs) && OrbDropsOn()) {
			DropOrbs(object);
		} else if (utils::enum_helper<DropType>::test(dropType, DropType::Orbs)) {
			float orbDifficultyScale;
			if (mChainData.GetLevelIndex() < 72) {
				orbDifficultyScale = 5.f;
			} else {
				orbDifficultyScale = 1.f;
			}

			uint32_t orbType = 1;
			uint32_t orbServerEvent = 0;
			switch (orbType) {
				case 1:
					orbType = utils::hash_id("HealthOrb.Noun");
					orbServerEvent = utils::hash_id("health_orb_drop.ServerEventDef");
					break;

				case 2:
					orbType = utils::hash_id("ManaOrb.Noun");
					orbServerEvent = utils::hash_id("mana_orb_drop.ServerEventDef");
					break;

				case 3:
					orbType = utils::hash_id("ResurrectOrb.Noun");
					orbServerEvent = utils::hash_id("resurrect_orb_drop.ServerEventDef");
					break;
			}

			if (orbType) {
				ServerEvent serverEvent;
				serverEvent.mServerEventDef = orbServerEvent;
				serverEvent.mTargetPoint = position;

				const auto& object = mObjectManager->Create(orbType);
				object->SetPosition(position);

				SendObjectCreate(object);
				SendServerEvent(serverEvent);
			}
		}

		if (utils::enum_helper<DropType>::test(dropType, DropType::Catalysts)) {
			auto crystalFind = targetObject->GetAttributeValue(AttributeType::CrystalFind);
			switch (object->GetTeam()) {
				case 2:
					break;

				default:
					break;
			}

			static uint64_t test_id = 0;

			Catalyst catalyst(CatalystType::AttackSpeed, CatalystRarity::Common, false);

			const auto& object = mObjectManager->Create(catalyst.GetNounId());
			object->SetPosition(position);

			const auto& lootData = object->CreateLootData();
			lootData->SetId(++test_id);
			lootData->SetCatalyst(catalyst);

			const auto& interactableData = object->CreateInteractableData();
			interactableData->SetUsesAllowed(1);
			interactableData->SetTimesUsed(0);
			interactableData->SetAbility(utils::hash_id("PickUpLoot"));

			SendObjectCreate(object);
		}

		if (utils::enum_helper<DropType>::test(dropType, DropType::DNA)) {
			//
		}

		if (utils::enum_helper<DropType>::test(dropType, DropType::Loot)) {
			//
		}
	}

	SquadVitals Instance::GetSquadVitals() const {
		// 0x9faae0: every player's three slots, the deployed hero from its object, a reserve hero from its
		// labs record (SlotVitals). INFERRED: a slot with no hero is left out.
		std::vector<HeroVitals> heroes;
		for (const auto& [_, player] : mPlayers) {
			const auto deployed = player->GetDeployedCharacterObject();
			for (uint32_t slot = 0; slot < SquadState::slots; ++slot) {
				const auto object = player->GetCharacterObject(slot);
				if (!object) {
					continue;
				}
				if (object == deployed) {
					heroes.push_back(SlotVitals(true, object->GetHealth(), object->GetMaxHealth(), object->GetMana(), object->GetMaxMana()));
				} else {
					const auto& record = player->GetCharacter(slot);
					heroes.push_back(SlotVitals(false, record.GetHealth(), record.GetMaxHealth(), record.GetMana(), record.GetMaxMana()));
				}
			}
		}
		return AverageVitals(heroes);
	}

	bool Instance::OrbDropsOn() const {
		return mOrbDropsForCheck && Config::GetBool(ConfigKey::CONFIG_ORB_DROPS);
	}

	void Instance::AgeOrbsForCheck(uint64_t ms) {
		for (auto& [_, expiry] : mOrbExpiry) {
			expiry = expiry > ms ? expiry - ms : 0;
		}
	}

	void Instance::DropOrbs(const ObjectPtr& object) {
		// What the drop is worth (0x9ce140): an NPC's class challengeValue, else its interactable's (an
		// obelisk's, from its marker). With neither there are no orbs (the flag that gives 1000 is never set).
		int32_t challenge = 0;
		const auto& noun = object->GetNoun();
		if (const auto& npcClass = noun ? noun->GetNonPlayerClassData() : nullptr) {
			challenge = npcClass->GetChallengeValue();
		} else if (const auto& interactable = object->GetInteractableData()) {
			challenge = interactable->GetChallengeValue();
		}
		const float scale = DirectorTuning::Game().GetOrbScale(mDirectorDifficulty);
		const auto points = static_cast<int32_t>(static_cast<float>(challenge) * scale);
		const auto now = utils::get_milliseconds();
		const OrbTuning tuning;
		const auto orbs = RollDeathOrbs(challenge, scale, GetSquadVitals(), tuning, mResurrectOrbs, now, *mOrbRandom);
		if (orbs.empty()) {
			return;
		}

		// The drop point is the navmesh point nearest the object (0x9e8d50); the orbs land around it
		// (0x9cbde0). APPROXIMATE: they are put where they land, without the client's lob (0xa2ef00,
		// 2.5 m high, 0.5 s).
		glm::vec3 dropPoint = object->GetPosition();
		OrbScatter::Snap snap;
		if (mNavMesh && mNavMesh->IsLoaded()) {
			const auto layer = mNavMesh->LayerForPoint();
			if (const auto point = mNavMesh->Project(dropPoint, layer, NavMesh::defaultProjectDistance)) {
				dropPoint = *point;
			}
			snap = [mesh = mNavMesh, layer](const glm::vec3& point) {
				return mesh->Project(point, layer, NavMesh::defaultProjectDistance);
			};
		}
		OrbScatter scatter(dropPoint, snap);

		for (const auto kind : orbs) {
			const char* nounName = "HealthOrb.Noun";
			const char* eventName = "health_orb_drop.ServerEventDef";
			if (kind == OrbKind::Mana) {
				nounName = "ManaOrb.Noun";
				eventName = "mana_orb_drop.ServerEventDef";
			} else if (kind == OrbKind::Resurrect) {
				nounName = "ResurrectOrb.Noun";
				eventName = "resurrect_orb_drop.ServerEventDef";
			}

			const auto orb = mObjectManager->Create(utils::hash_id(nounName));
			if (!orb) {
				continue;
			}
			orb->SetPosition(scatter.Next(mOrbScatterRandom));
			// The resurrect orb is touched: its noun's interactable, PickUpResurrectOrb, once.
			InteractableData* interactableData = nullptr;
			if (const auto& orbNoun = orb->GetNoun(); orbNoun && orbNoun->GetInteractable()) {
				const auto& nounInteractable = *orbNoun->GetInteractable();
				interactableData = orb->CreateInteractableData().get();
				interactableData->SetAbility(utils::hash_id(nounInteractable.ability));
				interactableData->SetUsesAllowed(nounInteractable.usesAllowed);
				interactableData->SetTimesUsed(0);
				interactableData->SetChallengeValue(nounInteractable.challengeValue);
			}

			ServerEvent drop;
			drop.mServerEventDef = utils::hash_id(eventName);
			drop.mPosition = dropPoint;
			drop.mTargetPoint = dropPoint;
			if (SendObjectCreate(orb) && interactableData) {
				for (const auto& [_, client] : mServer->GetClients()) {
					mServer->SendInteractableDataUpdate(client, orb, *interactableData);
				}
			}
			SendServerEvent(drop);

			if (const auto& orbNoun = orb->GetNoun(); orbNoun && orbNoun->GetLifetime() > 0.f) {
				mOrbExpiry.emplace_back(orb->GetId(), now + static_cast<uint64_t>(orbNoun->GetLifetime() * 1000.f));
			}
			if (mLua) {
				mLua->Trace(std::format("ORB drop object={} orb={} kind={} challenge={} points={}", object->GetId(), orb->GetId(),
					static_cast<uint32_t>(kind), challenge, points));
			}
		}
	}

	void Instance::UpdateOrbs() {
		if (!OrbDropsOn()) {
			return;
		}

		// INFERRED: the server removes a dropped orb at its noun's lifetime (30 s). Placed orbs have none.
		const auto now = utils::get_milliseconds();
		std::erase_if(mOrbExpiry, [this, now](const auto& entry) {
			const auto orb = mObjectManager->Get(entry.first);
			if (!orb || orb->IsMarkedForDeletion()) {
				return true;
			}
			if (now < entry.second) {
				return false;
			}
			orb->MarkForDeletion();
			return true;
		});

		// A health or mana orb is picked up when a living deployed hero enters its trigger box: onEnter
		// Orb_Pickup, a native trigger callback (registered by 0xf53c10) that the client leaves to the
		// server (0x9c98a0 does nothing). The box keeps who is inside as the client's volumes do
		// (TriggerOccupancy), so a hero who stays inside does not pick it up again until it comes back in.
		// INFERRED: only a living deployed hero takes an orb; it gets HealthOrbPercentage or
		// ManaOrbPercentage of the maximum, times 1 + OrbEffectiveness; a hero who is full is told so
		// (*_orb_full) at most every 2 s, and the orb stays.
		constexpr float reach = 4.f;
		constexpr uint64_t fullMessageMs = 2000;
		const OrbTuning tuning;
		std::map<uint32_t, std::vector<uint32_t>> inside;
		std::map<uint32_t, std::pair<PlayerPtr, ObjectPtr>> heroes;
		for (const auto& [_, player] : mPlayers) {
			const auto hero = player->GetDeployedCharacterObject();
			if (!hero || hero->GetHealth() <= 0 || hero->IsMarkedForDeletion() || !hero->HasCombatantData()) {
				continue;
			}
			heroes.emplace(hero->GetId(), std::make_pair(player, hero));
			for (const auto& orb : mObjectManager->GetObjectsInRadius(BoundingSphere(hero->GetPosition(), reach), { NounType::HealthOrb, NounType::ManaOrb })) {
				const auto& noun = orb->GetNoun();
				if (!noun || orb->IsMarkedForDeletion() || !noun->GetTriggerBox() || noun->GetTriggerBox()->onEnter != "Orb_Pickup") {
					continue;
				}
				const auto& box = *noun->GetTriggerBox();
				if (TriggerArea::Box(orb->GetPosition() + box.center, box.halfSize, glm::vec3(0.f, 1.f, 0.f))
					.Touches(hero->GetPosition(), hero->GetFootprintRadius())) {
					inside[orb->GetId()].push_back(hero->GetId());
				}
			}
		}
		// An orb someone was in hears its exits too.
		for (const auto& [orbId, _] : mOrbOccupancy) {
			inside.try_emplace(orbId);
		}

		for (const auto& [orbId, heroIds] : inside) {
			const auto orb = mObjectManager->Get(orbId);
			if (!orb || orb->IsMarkedForDeletion() || !orb->GetNoun()) {
				mOrbOccupancy.erase(orbId);
				continue;
			}
			const auto entered = mOrbOccupancy[orbId].Update(heroIds).entered;
			if (heroIds.empty()) {
				mOrbOccupancy.erase(orbId);
			}
			for (const auto heroId : entered) {
				const auto found = heroes.find(heroId);
				if (found == heroes.end()) {
					continue;
				}
				const auto& [player, hero] = found->second;
				const bool health = orb->GetNoun()->GetType() == NounType::HealthOrb;
				const float effectiveness = hero->GetAttributeValue(AttributeType::OrbEffectiveness);
				const auto amount = health ?
					OrbRestore(hero->GetHealth(), hero->GetMaxHealth(), tuning.healthOrbPercentage, effectiveness) :
					OrbRestore(hero->GetMana(), hero->GetMaxMana(), tuning.manaOrbPercentage, effectiveness);
				ServerEvent event;
				event.mObjectId = hero->GetId();
				event.mTargetPoint = orb->GetPosition();
				if (!amount) {
					if (auto& last = mOrbFullMs[hero->GetId()]; now - last >= fullMessageMs) {
						last = now;
						event.mServerEventDef = utils::hash_id(health ? "health_orb_full.ServerEventDef" : "mana_orb_full.ServerEventDef");
						SendServerEvent(event);
						if (mLua) {
							mLua->Trace(std::format("ORB full object={} orb={}", hero->GetId(), orb->GetId()));
						}
					}
					continue;
				}

				if (health) {
					hero->SetHealth(hero->GetHealth() + *amount);
				} else {
					hero->SetMana(hero->GetMana() + *amount);
				}
				player->SyncCharacterData();
				event.mServerEventDef = utils::hash_id(health ? "health_orb_pickup.ServerEventDef" : "mana_orb_pickup.ServerEventDef");
				event.mTextValue = static_cast<int32_t>(std::lround(*amount));
				SendServerEvent(event);
				orb->MarkForDeletion();
				mOrbOccupancy.erase(orbId);
				if (mLua) {
					mLua->Trace(std::format("ORB pickup object={} orb={} {}={}", hero->GetId(), orb->GetId(), health ? "health" : "mana", event.mTextValue));
				}
				break;
			}
		}
	}

	void Instance::DropCatalyst(const PlayerPtr& player, uint32_t catalystSlot) {
		if (!player) {
			return;
		}

		auto characterObject = player->GetDeployedCharacterObject();
		if (!characterObject) {
			return;
		}

		auto catalyst = player->GetCatalyst(catalystSlot);
		if (!catalyst) {
			return;
		}

		player->SetCatalyst(Catalyst(), catalystSlot);
		{
			static uint64_t lootId = 0;

			auto object = mObjectManager->Create(catalyst.GetNounId());
			object->SetPosition(characterObject->GetPosition());
			object->SetInteractableState(0);

			const auto& lootData = object->CreateLootData();
			lootData->SetId(++lootId);
			lootData->SetCatalyst(catalyst);

			const auto& interactableData = object->CreateInteractableData();
			interactableData->SetUsesAllowed(1);
			interactableData->SetTimesUsed(0);
			interactableData->SetAbility(utils::hash_id("PickUpLoot"));

			SendObjectCreate(object);
		}
	}

	void Instance::DropCatalyst() {
		const auto& clients = mServer->GetClients();
		if (clients.empty()) {
			return;
		}

		const auto& firstClient = clients.begin()->second;
		const auto& player = firstClient->GetPlayer();

		auto characterObject = player->GetDeployedCharacterObject();
		if (!characterObject) {
			return;
		}

		auto position = characterObject->GetPosition();

		static uint64_t lootId = 0;
		for (uint32_t i = 0; i < 4; ++i) {
			Catalyst catalyst(static_cast<CatalystType>(i), static_cast<CatalystRarity>(i % 3), i & 1);

			auto object = mObjectManager->Create(catalyst.GetNounId());
			object->SetPosition(position);
			object->SetInteractableState(0);

			const auto& lootData = object->CreateLootData();
			lootData->SetId(++lootId);
			lootData->SetCatalyst(catalyst);

			const auto& interactableData = object->CreateInteractableData();
			interactableData->SetUsesAllowed(1);
			interactableData->SetTimesUsed(0);
			interactableData->SetAbility(utils::hash_id("PickUpLoot"));

			if (SendObjectCreate(object)) {
				for (const auto& [_, client] : clients) {
					mServer->SendLootDataUpdate(client, object, *lootData);
					mServer->SendInteractableDataUpdate(client, object, *interactableData);
				}
			}

			mObjects.push_back(std::move(object));
			position.x += 5;
		}
	}

	void Instance::BeamOut(const PlayerPtr& player) {
		// PlayerStatusUpdate {0x20, 1.0} has one sender in the client: HUD_BeamOut.swf's button
		// (MaxisBeamOut.OnBeamOutClicked, 0x41b9f0 -> 0x4e4f80), once per level (game+0x3da8). The
		// client makes that button ready only once mbBossComplete has held for 2 s (11 s without
		// mbBossHorde; 0x4e2740 sets hud+0xab, 0x41b9a0 reads it). It is RETURN TO SHIP at the level's
		// end, not a way to leave early.
		const auto& client = mServer->GetClient(player->GetId());
		if (client && Config::GetBool(ConfigKey::CONFIG_LEVEL_END)) {
			BeamOutAtLevelEnd(player);
			return;
		}

		// With LEVEL_END off, the old stand-in: the vote screen with fixed medals.
		if (client) {
			mChainData.SetCompleted(true);
			mChainData.SetProgression(1);

			mCashOutData = {};
			mCashOutData.planetsCompleted = 2;
			mCashOutData.goldMedals.fill(3);
			mCashOutData.silverMedals.fill(1);
			mCashOutData.bronzeMedals.fill(4);
			mCashOutData.rarifiedChance64.fill(50);
			mCashOutData.purifiedChance74.fill(30);
			FillCashOutRewards();

			mServer->SendReconnectPlayer(client, GameState::ChainVoting);
			mServer->SendDebugPing(client);
		}

		/*
		ClientEvent cashOutEvent;
		cashOutEvent.SetEventId(ClientEventID::PlayerCashOut);

		SendServerEvent(player, cashOutEvent);
		*/
	}

	/*
		HealthOrb.noun - Orb_Pickup
		HealthOrbPlaced.noun - Orb_Pickup
		JuggernautOrb.noun - Juggernaut_Pickup
		Loot_drop.noun - PickupLoot
		loot_questCrystal.noun - PickupQuestCrystal
		ManaOrb.noun - Orb_Pickup
		ManaOrbPlaced.noun - Orb_Pickup
		ResurrectOrb.noun - PickupResurrectOrb
		DNA.noun - DNA_Pickup
	*/

	bool Instance::SendObjectCreate(const ObjectPtr& object) {
		if (!object) {
			return false;
		}
#if 0
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectCreate(client, object);
		}
#else
		// Not for any client, so none of its updates go either (SendObjectUpdate stops here).
		if (!mGameStarted || object->IsServerOnly()) {
			return false;
		}

		auto flags = object->GetFlags();
		if (flags & Object::Created) {
			return true;
		}

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectCreate(client, object);
		}

		object->SetFlags(flags | Object::Created);
		object->ResetUpdateBits();

		// Once the client knows the object and where it is: a passive's packets name it, and
		// some passives place things around it when they start.
		StartPassive(object);
#endif
		return true;
	}

	void Instance::StartPassive(const ObjectPtr& object) {
		// The level's scenery stands there only (LEVEL_DESTRUCTIBLES): a Gravitic Stabilizer's slow aura
		// (InstrumentSlowAura) waits for the machines to be breakable.
		// A breakable one runs its passive (LEVEL_BREAKABLES): the slow aura ends with the machine.
		if (mLua && mScriptsReady && !object->IsInSquadReserve() && (!object->IsLevelScenery() || object->IsBreakable())) {
			PassiveModifiers(*mLua).Start(object);
		}
	}

	void Instance::StopPassive(const ObjectPtr& object) {
		if (mLua && mScriptsReady) {
			PassiveModifiers(*mLua).Stop(object);
		}
	}

	void Instance::SendObjectDelete(const ObjectPtr& object) {
		if (object) {
			mAnimationTrace.Forget(object->GetId());
		}
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectDelete(client, object);
		}
	}

	void Instance::SendObjectDelete(const std::vector<ObjectPtr>& objects) {
		// The clients never had a server-only object.
		std::vector<ObjectPtr> sent;
		for (const auto& object : objects) {
			if (object) {
				mAnimationTrace.Forget(object->GetId());
			}
			if (object && !object->IsServerOnly()) {
				sent.push_back(object);
			}
		}
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectDelete(client, sent);
		}
	}

	void Instance::SendObjectUpdate(const ObjectPtr& object, bool reliable) {
		if (!SendObjectCreate(object)) {
			return;
		}

		auto flags = object->GetFlags();
		// A walker's turn or walk that nothing sent yet (a script's TurnToFace, the AI facing its target)
		// goes to every client at once as its command, not as a reflection of the locomotion: that one
		// never held the goal or the facing, so the turns never reached the clients.
		const auto& walkerLocomotion = object->GetLocomotionData();
		const bool walkerMove = (flags & Object::UpdateLocomotion) && object->IsNpcWalker() && walkerLocomotion &&
			!(walkerLocomotion->GetGoalFlags() & 0x020);
		if (walkerMove) {
			MoveWalker(object, false, false);
			// Sent, or left marked for the next update.
			flags = (flags & ~Object::UpdateLocomotion) | (object->GetFlags() & Object::UpdateLocomotion);
		}
		const bool walkerStop = (flags & Object::UpdateLocomotion) && object->IsNpcWalker() && !walkerMove;
		auto newFlags = flags;

		for (const auto& [_, client] : mServer->GetClients()) {
			// A client has no player until its hello has been handled.
			const auto& player = client->GetPlayer();
			if (!player) {
				std::cout << "Object update for a client with no player." << std::endl;
				continue;
			}

			if (object == player->GetDeployedCharacterObject()) {
				player->SyncCharacterData();
			}

			if (object->mDataBits.any()) {
				mServer->SendObjectUpdate(client, object, reliable ? RakNet::StateReliability : UNRELIABLE);
			}

			if (flags & Object::UpdateCombatant) {
				mServer->SendCombatantDataUpdate(client, object, *object->GetCombatantData());
				newFlags &= ~Object::UpdateCombatant;
			}

			if (flags & Object::UpdateAttributes) {
				mServer->SendAttributeDataUpdate(client, object, *object->GetAttributeData());
				newFlags &= ~Object::UpdateAttributes;
			}

			if (flags & Object::UpdateLootData) {
				mServer->SendLootDataUpdate(client, object, *object->GetLootData());
				newFlags &= ~Object::UpdateLootData;
			}

			if (flags & Object::UpdateAgentBlackboardData) {
				mServer->SendAgentBlackboardUpdate(client, object, *object->GetAgentBlackboardData());
				newFlags &= ~Object::UpdateAgentBlackboardData;
			}

			if (flags & Object::UpdateInteractableData) {
				mServer->SendInteractableDataUpdate(client, object, *object->GetInteractableData());
				newFlags &= ~Object::UpdateInteractableData;
			}

			if ((flags & Object::UpdateLocomotion) && !walkerMove) {
				const auto& locomotion = object->GetLocomotionData();
				if (object->IsPlayerControlled()) {
					// Only the server marks a hero's locomotion (a player's walk is sent in MoveObject): a
					// script's stop or turn, which the hero's own client takes only this way (see MoveObject).
					mServer->SendLocomotionMove(client, object, *locomotion);
				} else {
					// The client flies a projectile itself from its parameters.
					if (!object->IsProjectile() && (locomotion->GetGoalFlags() & 0x20)) {
						// As in MoveObject: only a teleport moves the client's object, a stop only stops it.
						if (locomotion->IsTeleport()) {
							mServer->SendObjectTeleport(client, object, object->GetPosition(),
								OrientationFromDirection(locomotion->GetFacing()).value_or(object->GetOrientation()));
						} else {
							mServer->SendObjectPlayerMove(client, object, *locomotion);
						}
					} else {
#if 0 // If unreliable update
						mServer->SendLocomotionDataUnreliableUpdate(client, object, locomotion->GetGoalPosition());
#else
						mServer->SendLocomotionDataUpdate(client, object, *locomotion);
#endif
					}
				}
				newFlags &= ~Object::UpdateLocomotion;
			}
		}

		if (walkerStop) {
			// The stop went to every client; a teleport reset their command to a stop as well (0xa14d70).
			const auto& locomotion = object->GetLocomotionData();
			locomotion->GetSends().CommandSent(locomotion->GetCommand(), GetTime());
		}
		if ((flags & Object::UpdateLocomotion) && !walkerMove && object->GetLocomotionData()) {
			// Sent to every client.
			object->GetLocomotionData()->ClearTeleport();
		}
		object->SetFlags(newFlags);
		object->ResetUpdateBits();
	}

	void Instance::SendAnimationState(const ObjectPtr& object, uint32_t state, bool overlay, float scale, uint32_t gate) {
		if (!object) {
			return;
		}

		// A hero's every send; an NPC's when its state changes (AnimationTrace).
		const auto& noun = object->GetNoun();
		if (const auto line = mAnimationTrace.Line(object->GetId(), noun ? std::string_view(noun->GetName()) : "-",
				object->IsPlayerControlled(), state, overlay, scale, gate)) {
			mLua->Trace(*line);
		}

		// The real clock, not the update's (up to 50 ms behind): the client starts the animation there
		// (0x53a1f0 converts it with 0x9d2a00), as the native server stamps it now (0xa66a50).
		const auto timestamp = utils::get_milliseconds();
		if (!overlay) {
			object->mLastAnimationState = state;
			object->mLastAnimationPlayTime = timestamp;
		}

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendAnimationState(client, object, state, timestamp, overlay, scale, gate);
		}
	}

	void Instance::SendDeathAnimation(const ObjectPtr& object, uint32_t state) {
		if (!object) {
			return;
		}
		SendAnimationState(object, state);
		// One the client drops while another animation plays (its state has no shouldInterruptOthers) is
		// sent again until that animation is over. A hero's is left alone: its client plays its own.
		if (!object->IsPlayerControlled() && Config::GetBool(ConfigKey::CONFIG_DEATH_ANIMATION_RESEND) &&
			AnimStates::Instance().CanBeSentAgain(state)) {
			mDeathResends.Add(object->GetId(), state, utils::get_milliseconds());
		}
	}

	void Instance::UpdateDeathAnimations(uint64_t) {
		if (mDeathResends.Count() == 0) {
			return;
		}
		mDeathResends.Update(utils::get_milliseconds(),
			[this](uint32_t id, uint32_t state) {
				const auto object = mObjectManager->Get(id);
				return object && !object->IsMarkedForDeletion() && object->GetHealth() <= 0 && object->GetLastAnimationState() == state;
			},
			[this](uint32_t id, uint32_t state) {
				SendAnimationState(mObjectManager->Get(id), state);
			});
	}

	void Instance::SendObjectGfxState(const ObjectPtr& object, uint32_t state) {
		if (!object) {
			return;
		}

		const auto timestamp = GetTime();
		object->mGraphicsState = state;
		object->mGraphicsStateStartTime = timestamp;

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendObjectGfxState(client, object, state, timestamp);
		}
	}

	// Every effect and client event the server sends, for reading a session back: the packet log names
	// only the packet. A dropped one (nothing to show, or no player) is traced too.
	void Instance::TraceServerEvent(const ServerEventBase& serverEvent, std::string_view to) {
		if (mLua) {
			mLua->Trace(std::format("SERVEREVENT {} to={}", serverEvent.Describe(), to));
		}
	}

	void Instance::SendServerEvent(const ServerEventBase& serverEvent) {
		if (!serverEvent) {
			TraceServerEvent(serverEvent, "dropped");
			return;
		}
		TraceServerEvent(serverEvent, "all");

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendServerEvent(client, serverEvent);
		}
	}

	void Instance::SendServerEvent(const PlayerPtr& player, const ServerEventBase& serverEvent) {
		if (!serverEvent || !player) {
			TraceServerEvent(serverEvent, "dropped");
			return;
		}
		TraceServerEvent(serverEvent, std::format("player{}", static_cast<uint32_t>(player->GetId())));

		const auto& client = mServer->GetClient(player->GetId());
		if (client) {
			mServer->SendServerEvent(client, serverEvent);
		}
	}

	void Instance::SendCombatEvent(const CombatEvent& combatEvent) {
		// The numbers the client shows, for reading a session back (damage, heals, kills, crits).
		if (mLua) {
			mLua->Trace(std::format("COMBAT target={} source={} delta={:.2f} hp={} flags=0x{:x}", combatEvent.mTargetId,
				combatEvent.mSourceId, combatEvent.mDeltaHealth, combatEvent.mIntegerHpChange, std::to_underlying(combatEvent.mFlags)));
		}
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendCombatEvent(client, combatEvent);
		}
	}

	void Instance::SendCooldownUpdate(const ObjectPtr& object, uint32_t id, uint64_t start, uint32_t duration) {
		if (!object) {
			return;
		}

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendCooldownUpdate(client, object, id, start, duration);
		}
	}

	void Instance::SendModifierCreated(const ObjectPtr& object, const ModifierInstance& modifier) {
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendModifierCreated(client, object, modifier);
		}
	}

	void Instance::SendModifierUpdated(const ObjectPtr& object, const ModifierInstance& modifier, bool restarted) {
		// This start time tells the client to keep the one it has.
		constexpr uint64_t keepStart = 0xFFFFFFFFFFFFFFFFULL;

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendModifierUpdated(client, object, modifier.id, restarted ? modifier.startMs : keepStart, modifier.stackCount, modifier.spec.bound);
		}
	}

	void Instance::SendModifierDeleted(const ObjectPtr& object, uint32_t id) {
		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendModifierDeleted(client, object, id);
		}
	}

	void Instance::SendLabsPlayerUpdate(const PlayerPtr& player) {
		if (!player || !player->NeedUpdate()) {
			return;
		}

		for (const auto& [_, client] : mServer->GetClients()) {
			mServer->SendLabsPlayerUpdate(client, player);
		}

		player->ResetUpdateBits();
	}

	void Instance::PickupLoot(const PlayerPtr& player, const ObjectPtr& object) {
		if (!player || !object || object->IsMarkedForDeletion()) {
			return;
		}

		object->MarkForDeletion();
		if (!object->HasLootData()) {
			return;
		}

		// LOOT_DROPS: a dropped container's item goes into the picker's ledger (handed over with the Cash
		// Out) and the client's in-level inventory under its own nonzero id. A DNA object clicked instead
		// of walked over gives its DNA. INFERRED: the picker's player gets it (single player; the
		// multiplayer LootRoll is not built).
		if (const auto dna = mDnaDrops.find(object->GetId()); dna != mDnaDrops.end()) {
			mRewardLedger.AddDna(player->GetId(), dna->second);
			mDnaDrops.erase(dna);
			return;
		}
		if (const auto drop = mItemDrops.find(object->GetId()); drop != mItemDrops.end()) {
			const auto pickupId = mRewardLedger.AddPickup(player->GetId(), drop->second);
			ClientEvent lootEvent;
			lootEvent.SetLootPickup(player->GetId(), *object->GetLootData(), pickupId);
			SendServerEvent(lootEvent);
			if (mLua) {
				mLua->Trace(std::format("LOOT pickup player={} object={} id={} rigblock={} rarity={}", player->GetId(), object->GetId(), pickupId,
					drop->second.rigblock, drop->second.rarity));
			}
			mItemDrops.erase(drop);
			return;
		}

		ClientEvent lootEvent;
		lootEvent.SetLootPickup(player->GetId(), *object->GetLootData());
		SendServerEvent(lootEvent);
	}

	void Instance::PickupCatalyst(const PlayerPtr& player, const ObjectPtr& object) {
		if (!player || !object || object->IsMarkedForDeletion()) {
			return;
		}

		uint32_t slot = player->GetOpenCatalystSlot();
		if (slot != 0xFFFFFFFF) {
			object->MarkForDeletion();
			
			const auto& lootData = object->GetLootData();
			if (!lootData) {
				// Actual object contains no catalyst, ignore.
				return;
			}

			auto catalyst = Catalyst(*lootData);
			player->SetCatalyst(catalyst, slot);

			const auto& client = mServer->GetClient(player->GetId());
			mServer->SendCrystalMessage(client, 0, 0, slot, catalyst);
		} else {
			// TODO: add bounce
			ClientEvent catalystEvent;
			catalystEvent.SetCatalystPickup(player->GetId());
			SendServerEvent(catalystEvent);
		}
	}
}
