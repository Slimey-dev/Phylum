
// Include
#include "object.h"

#include "aicontrol.h"
#include "aitargeting.h"
#include "attackerdamage.h"
#include "attributemirror.h"
#include "facing.h"
#include "hitdescriptors.h"
#include "gambitrunner.h"
#include "objectmanager.h"
#include "instance.h"
#include "catalyst.h"
#include "config.h"
#include "castpayment.h"
#include "difficultytuning.h"
#include "magicnumbers.h"
#include "npcscaling.h"
#include "statshares.h"

#include "sporenet/part.h"

#include "utils/functions.h"
#include "utils/log.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <optional>
#include <utility>

// difficulty tuning

// Game
namespace Game {
	namespace {
		std::atomic<uint64_t> sBrainTicks { 0 };
	}

	// CombatantData
	void CombatantData::WriteTo(RakNet::BitStream& stream) const {
		using RakNet::bytes_to_bits;
		using RakNet::ReallocateStream;

		constexpr auto size = bytes_to_bits(0x70);

		auto writeOffset = ReallocateStream(stream, size);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x40));
		Write(stream, mHitPoints);
		Write(stream, mManaPoints);

		stream.SetWriteOffset(writeOffset + size);
	}

	void CombatantData::WriteReflection(RakNet::BitStream& stream) const {
		RakNet::reflection_serializer<2> reflector(stream);
		reflector.begin();
		reflector.write<0>(mHitPoints);
		reflector.write<1>(mManaPoints);
		reflector.end();
	}

	// InteractableData
	InteractableData::InteractableData(const ObjectPtr& object) : mObject(object) {}

	uint32_t InteractableData::GetAbility() const {
		return mAbility;
	}

	void InteractableData::SetAbility(uint32_t ability) {
		mAbility = ability;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateInteractableData);
	}

	int32_t InteractableData::GetTimesUsed() const {
		return mTimesUsed;
	}

	void InteractableData::SetTimesUsed(int32_t timesUsed) {
		mTimesUsed = timesUsed;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateInteractableData);
	}

	int32_t InteractableData::GetUsesAllowed() const {
		return mUsesAllowed;
	}

	void InteractableData::SetUsesAllowed(int32_t usesAllowed) {
		mUsesAllowed = usesAllowed;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateInteractableData);
	}

	void InteractableData::WriteTo(RakNet::BitStream& stream) const {
		using RakNet::bytes_to_bits;
		using RakNet::ReallocateStream;

		constexpr auto size = bytes_to_bits(0x34);

		auto writeOffset = ReallocateStream(stream, size);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x08));
		Write(stream, mTimesUsed);
		Write(stream, mUsesAllowed);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x14));
		Write(stream, mAbility);

		stream.SetWriteOffset(writeOffset + size);
	}

	void InteractableData::WriteReflection(RakNet::BitStream& stream) const {
		RakNet::reflection_serializer<3> reflector(stream);
		reflector.begin();
		reflector.write<0>(mTimesUsed);
		reflector.write<1>(mUsesAllowed);
		reflector.write<2>(mAbility);
		reflector.end();
	}

	// LootData
	LootData::LootData(const ObjectPtr& object) : mObject(object) {}

	uint32_t LootData::GetRigblockAsset() const {
		return mRigblockAsset;
	}

	uint32_t LootData::GetPrefixAsset() const {
		return mPrefixAssetId;
	}

	uint32_t LootData::GetPrefixSecondaryAsset() const {
		return mSecondaryPrefixAssetId;
	}

	uint32_t LootData::GetSuffixAsset() const {
		return mSuffixAssetId;
	}

	int32_t LootData::GetLevel() const {
		return mItemLevel;
	}

	int32_t LootData::GetRarity() const {
		return mRarity;
	}

	int32_t LootData::GetCatalystLevel() const {
		return mCatalystLevel;
	}

	int32_t LootData::GetCatalystType() const {
		return mCatalystType;
	}

	bool LootData::IsCatalystPrismatic() const {
		return mCatalystPrismatic;
	}

	void LootData::SetId(uint64_t id) {
		mId = id;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateLootData);
	}

	void LootData::SetInstanceId(uint64_t id) {
		mInstanceId = id;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateLootData);
	}

	void LootData::SetPart(const SporeNet::Part& part) {
		mRigblockAsset = part.GetRigblockAssetHash();
		mSuffixAssetId = part.GetSuffixAssetHash();
		mPrefixAssetId = part.GetPrefixAssetHash();
		mSecondaryPrefixAssetId = part.GetPrefixSecondaryAssetHash();
		mItemLevel = part.GetLevel();
		mRarity = static_cast<int32_t>(SporeNet::ClientRarity(part.GetRarity()));
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateLootData);
	}

	void LootData::SetItem(uint32_t rigblock, uint32_t suffix, uint32_t prefix, uint32_t prefixSecondary, int32_t level, int32_t clientRarity) {
		mRigblockAsset = rigblock;
		mSuffixAssetId = suffix;
		mPrefixAssetId = prefix;
		mSecondaryPrefixAssetId = prefixSecondary;
		mItemLevel = level;
		mRarity = clientRarity;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateLootData);
	}

	void LootData::SetDNAAmount(float amount) {
		mDNAAmount = amount;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateLootData);
	}

	void LootData::SetCatalyst(const Catalyst& catalyst) {
		mCatalystType = static_cast<int32_t>(catalyst.GetType());
		mCatalystLevel = static_cast<int32_t>(catalyst.GetRarity());
		mCatalystPrismatic = catalyst.GetColor() == CatalystColor::Prismatic;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateLootData);
	}

	void LootData::WriteTo(RakNet::BitStream& stream) const {
		using RakNet::bytes_to_bits;
		using RakNet::ReallocateStream;

		constexpr auto size = bytes_to_bits(0x80);

		auto writeOffset = ReallocateStream(stream, size);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x08));
		Write(stream, mCatalystLevel);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x10));
		Write(stream, mId);
		Write(stream, mRigblockAsset);
		Write(stream, mSuffixAssetId);
		Write(stream, mPrefixAssetId);
		Write(stream, mSecondaryPrefixAssetId);
		Write(stream, mItemLevel);
		Write(stream, mRarity);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x40));
		Write(stream, mInstanceId);
		Write(stream, mDNAAmount);

		stream.SetWriteOffset(writeOffset + size);
	}

	void LootData::WriteReflection(RakNet::BitStream& stream) const {
		RakNet::reflection_serializer<10> reflector(stream);
		reflector.begin();
		reflector.write<0>(mCatalystLevel);
		reflector.write<1>(mId);
		reflector.write<2>(mRigblockAsset);
		reflector.write<3>(mSuffixAssetId);
		reflector.write<4>(mPrefixAssetId);
		reflector.write<5>(mSecondaryPrefixAssetId);
		reflector.write<6>(mItemLevel);
		reflector.write<7>(mRarity);
		reflector.write<8>(mInstanceId);
		reflector.write<9>(mDNAAmount);
		reflector.end();
	}

	// AgentBlackboard
	AgentBlackboard::AgentBlackboard(const ObjectPtr& object) : mObject(object) {}

	uint32_t AgentBlackboard::GetTargetId() const {
		return mTargetId;
	}

	void AgentBlackboard::SetTargetId(uint32_t id) {
		mTargetId = id;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateAgentBlackboardData);
	}

	uint32_t AgentBlackboard::GetNumAttackers() const {
		return mNumAttackers;
	}

	void AgentBlackboard::SetNumAttackers(uint32_t attackers) {
		mNumAttackers = attackers;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateAgentBlackboardData);
	}

	StealthType AgentBlackboard::GetStealthType() const {
		return mStealthType;
	}

	void AgentBlackboard::SetStealthType(StealthType stealthType) {
		mStealthType = stealthType;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateAgentBlackboardData);
	}

	bool AgentBlackboard::IsInCombat() const {
		return mInCombat;
	}

	void AgentBlackboard::SetInCombat(bool inCombat) {
		mInCombat = inCombat;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateAgentBlackboardData);
	}

	bool AgentBlackboard::IsTargetable() const {
		return mTargetable;
	}

	void AgentBlackboard::SetTargetable(bool targetable) {
		mTargetable = targetable;
		mObject->SetFlags(mObject->GetFlags() | Object::Flags::UpdateAgentBlackboardData);
	}

	void AgentBlackboard::WriteTo(RakNet::BitStream& stream) const {
		using RakNet::bytes_to_bits;
		using RakNet::ReallocateStream;

		constexpr auto size = bytes_to_bits(0x598);

		auto writeOffset = ReallocateStream(stream, size);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x550));
		Write(stream, mTargetId);
		Write(stream, mInCombat);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x556));
		Write(stream, mStealthType);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x578));
		Write(stream, mTargetable);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x57C));
		Write(stream, mNumAttackers);

		stream.SetWriteOffset(writeOffset + size);
	}

	void AgentBlackboard::WriteReflection(RakNet::BitStream& stream) const {
		RakNet::reflection_serializer<5> reflector(stream);
		reflector.begin();
		reflector.write<0>(mTargetId);
		reflector.write<1>(mInCombat);
		reflector.write<2>(mStealthType);
		reflector.write<3>(mTargetable);
		reflector.write<4>(mNumAttackers);
		reflector.end();
	}

	// Modifier
	Modifier::Modifier(const ObjectPtr& object, uint32_t id) : mObject(object), mId(id) {
		// 
	}

	uint32_t Modifier::GetDuration() const {
		return mDuration;
	}

	void Modifier::SetDuration(uint32_t duration) {
		mDuration = duration;
	}

	void Modifier::ResetDuration() {
		mTimestamp = mObject->GetGame().GetTime();
		mDirty = true;
	}

	uint8_t Modifier::GetStackCount() const {
		return mStackCount;
	}

	void Modifier::SetStackCount(uint8_t count) {
		mStackCount = count;
		mDirty = true;
	}

	// AI
	AI::AI(Object& object) : mObject(object), mBehavior(object) {
		InitBrain();
	}

	namespace {
		// How often an AI with gambits picks one: its conditions are scripts. A judgement call;
		// the client's AI does not run there, and Darkspin re-picks on each attack. The client's
		// blackboard keeps 500 and rand(500) (+8, +0xc), which no client code reads; a mob's first
		// think is spread over the period by its id instead.
		constexpr uint64_t thinkMilliseconds = 250;

		// Turns smaller than this are not worth an orientation update.
		constexpr float turnRadians = 0.01f;

		// Approximate: a cast that needs its agent holds it no longer than this. A script that never
		// ends (one waiting on something the server lacks) would otherwise freeze its agent for good.
		constexpr uint64_t longestHoldMilliseconds = 10000;

		// How far beyond a range to look for creatures, so a big one whose edge is inside still counts.
		constexpr float footprintSlack = 5.f;

		const char* StimulusName(AggroStimulus stimulus) {
			switch (stimulus) {
				case AggroStimulus::FirstAggro: return " stimulus=FirstAggro";
				case AggroStimulus::FirstAlert: return " stimulus=FirstAlert";
				case AggroStimulus::SubsequentAggro: return " stimulus=SubsequentAggro";
				default: return "";
			}
		}
	}

	void AI::OnTick() {
		// A corpse thinks no more: with AI_MOBS on, dead mobs kept choosing gambits, walking after
		// the heroes and casting. Its behavior is left once, which stops it where it fell.
		if (mObject.HasCombatantData() && mObject.GetHealth() <= 0) {
			if (!mDead) {
				mDead = true;
				mPursuit.Reset();
				mBehavior.Exit();
				if (RunsBrainDeath()) {
					Die();
				}
			}
			return;
		}
		// Brought back by something that did not go through Object::OnResurrect.
		if (mDead) {
			OnRevived();
		}

		// Hidden at creation for a brain it turned out not to run (a hero's summon).
		if (mHiddenAtSpawn && !UsesBrain()) {
			mHiddenAtSpawn = false;
			mObject.SetVisible(true);
		}

		if (!RunsGambits(mObject)) {
			// A summon whose hero is gone leaves its behavior with its gambits.
			mBehavior.Exit();
			TickWithoutGambits();
		} else if (UsesBrain()) {
			sBrainTicks.fetch_add(1, std::memory_order_relaxed);
			Brain();
		} else {
			Think();
		}
	}

	uint64_t AI::BrainTicksForCheck() {
		return sBrainTicks.load(std::memory_order_relaxed);
	}

	bool AI::UsesBrain() const {
		return RunsGambits(mObject) && !IsHeroSummon(mObject);
	}

	bool AI::RunsBrainDeath() const {
		return UsesBrain() || mDeathBehaviorForCheck;
	}

	bool AI::RunsDeathBehavior() const {
		return RunsBrainDeath() && IsCreatureTree();
	}

	void AI::OnRevived() {
		// Only a death OnTick has seen: a kill and a revive inside one update never left the live behavior,
		// and a heal that left it at 0 brought nothing back.
		if (!mDead || !mObject.HasCombatantData() || mObject.GetHealth() <= 0) {
			return;
		}
		mDead = false;
		// nBehavior_Death's exit undoes what it did, and the agent fights the ones it listed again.
		if (RunsBrainDeath()) {
			mBehavior.Exit();
			for (const auto id : mAggro.GetIds()) {
				RefreshAttackers(id);
			}
		}
	}

	void AI::Think() {
		auto& game = mObject.GetGame();
		const auto now = game.GetTime();
		if (now < mNextThink) {
			return;
		}
		mNextThink = now + thinkMilliseconds;

		const auto& definition = mObject.GetNoun()->GetAIDefinition();
		if (!definition) {
			return;
		}

		const auto* phase = CurrentPhase(*definition);
		if (!phase) {
			RunIdle(*definition);
			return;
		}

		const GambitRunner runner(mObject, game.GetLua(), [this] { return GetBestTarget(); });
		const auto cast = runner.Choose(*phase, mGambit);

		// Out of reach: walk up to the target, and cast once there. Left to idle, Sage's saplings
		// (a 0.75 bite) only followed Sage while it fought. Each summon takes its own side of the
		// target, turned by its id, or two pets coming from the same side stood inside each other.
		if (cast && !cast->inReach) {
			Pursue(*cast, runner.Range(*cast), static_cast<float>(mObject.GetId() % 4) - 1.5f);
			return;
		}
		// In reach where the server walked it, which is where its client has it: it casts now, even on
		// its way. (It waited for the walk while the server put it on its goal at once.)
		mPursuit.Reset();

		// Paid as a player's cast is (cooldown and mana; a manual ability pays in its script), or the
		// same gambit would go again on the next think.
		// Between attacks it stays in the fight while an enemy is still inside its perception circle
		// (around its owner, as PetTargeting checks); its idle (FollowOwner) ran it back to Sage
		// between every bite. Once the owner walks off, the enemy leaves the circle and it follows.
		if (!cast) {
			const auto target = GetBestTarget();
			if (target && InPerceptionCircle(target->GetPosition(), target->GetFootprintRadius())) {
				return;
			}
		}
		if (!cast || !game.PayForCast(mObject.shared_from_this(), cast->ability->GetId(), 1, 0).allowed) {
			RunIdle(*definition);
			return;
		}

		// The ability takes over the agent's movement, so the idle is left first: its exit step
		// stops the agent, which would undo the turn and the ability's own moves.
		mBehavior.Exit();
		if (definition->FaceTarget() && cast->target && cast->target.get() != &mObject) {
			TurnToward(cast->target);
		}
		if (cast->target && cast->target.get() != &mObject) {
			game.TraceReach(mObject.shared_from_this(), cast->target, cast->ability->GetId(), runner.Range(*cast));
		}
		Cast(cast->ability, cast->target, cast->position);
	}

	void AI::Pursue(const GambitCast& cast, float range, float slot) {
		const auto& locomotion = mObject.GetLocomotionData();
		if (!locomotion || !cast.target) {
			return;
		}
		// Held (a stun, a root, a cage, sleep, a pet's spawn cast): Behavior_MoveToRange's update returns
		// before MoveTowardObject while Immobilized is not 0, and the client freezes the mover anyway
		// (0x9ea1a0 -> 0x9e4a90). In the air (a knockback, a leap): the client plays the jump to its end
		// before it walks (0x9e9a30), and the line and height from mid-air are not where it lands. Both
		// go after the target again from where they stand once it is over.
		if (mObject.IsImmobilized() || locomotion->IsJumping()) {
			return;
		}

		// Where the client's MoveToRange ends its walk: both footprints and the range from the target's
		// centre (0xa149c0; the shipped GetAdjustedRange is the identity), so the cast is in range there.
		// The direction comes from where the server walked the agent; it used to come from the goal the
		// server had already put it on, and every resend turned that again around the target.
		auto& game = mObject.GetGame();
		const float distance = mObject.GetFootprintRadius() + cast.target->GetFootprintRadius() + range;
		// Neighbouring slots about two footprints apart along the circle, at most a radian (as the bite's
		// slots were). A whole radian on a ranged summon's 16-unit circle sent it 20 units sideways.
		const float step = distance > 0 ? std::min(1.f, 2.f * mObject.GetFootprintRadius() / distance) : 1.f;
		const float spread = slot * step;
		const bool newPursuit = mPursuit.GetTargetId() != cast.target->GetId();
		const auto goal = mPursuit.Next(cast.target->GetId(), mObject.GetPosition(), cast.target->GetPosition(),
			distance, spread, locomotion->IsWalking(), game.GetTime());
		if (!goal) {
			return;
		}
		if (newPursuit) {
			game.GetLua().Trace(std::format("PURSUIT object={} target={} distance={:.2f} spread={:.2f}",
				mObject.GetId(), cast.target->GetId(), distance, spread));
		}

		// The idle's exit stops the agent, so it goes before the walk, not after. That stop is not
		// sent: the walk replaces it at once, and a stop just before a walk only made the clients halt.
		{
			const MoveHold hold(game, mObject.GetId());
			mBehavior.Exit();
		}
		// A walk to that point, not a follow (as a follow, the turn before the bite, sent at the spot the
		// server had put the pet on, walked it back to its slot and broke the bite). The clients walk it
		// to the partial goal the server streams along the walk (Instance::MoveObject).
		locomotion->SetGoalPosition(*goal);
		game.MoveObject(mObject.shared_from_this(), *locomotion);
	}

	void AI::RunIdle(const AIDefinition& definition) {
		// An ability of the agent's that still runs owns its movement.
		if (mObject.GetLuaThread()) {
			return;
		}
		mBehavior.Run(mObject.IsInCombat() ? definition.GetCombatIdle() : definition.GetPassiveIdle());
	}

	void AI::OnRemoved() {
		mBehavior.Exit();

		// It fights nobody any more.
		const auto ids = mAggro.GetIds();
		mAggro.Clear();
		for (const auto id : ids) {
			RefreshAttackers(id);
		}
	}

	const Phase* AI::CurrentPhase(const AIDefinition& definition) const {
		// Every hero summon has one node. Mobs with several (behind AI_MOBS) start from the first;
		// the nodes' own conditions are not run yet.
		for (const auto& node : definition.GetNodes()) {
			if (const auto& phase = node.GetPhaseData()) {
				return phase.get();
			}
		}
		return nullptr;
	}

	std::vector<uint32_t> AI::GetAggroList() const {
		if (UsesBrain()) {
			return mAggro.GetIds();
		}

		const auto& data = mObject.GetNoun()->GetNonPlayerClassData();
		const float radius = data ? data->GetAggroRange() : 0.f;
		if (radius <= 0) {
			return {};
		}

		const auto objects = mObject.GetObjectManager().GetObjectsInRadius(BoundingSphere(mObject.GetPosition(), radius), { NounType::Creature });

		std::vector<TargetCandidate> candidates;
		candidates.reserve(objects.size());
		for (const auto& object : objects) {
			candidates.push_back({
				.id = object->GetId(),
				.position = object->GetPosition(),
				.team = object->GetTeam(),
				.alive = !object->IsMarkedForDeletion() && object->GetHealth() > 0,
				.targetable = object->IsTargetable(),
				.stealthed = object->GetStealthType() != StealthType::None
			});
		}

		// Attribute 0x22 lets the agent see stealthed targets (0x9e3e50).
		const bool detectsStealth = mObject.GetAttributeValue(AttributeType::StealthDetection) > 0;
		return OrderHostiles(mObject.GetPosition(), mObject.GetTeam(), radius, detectsStealth, candidates, mObject.GetId());
	}

	bool AI::InPerceptionCircle(const glm::vec3& point, float radius) const {
		const auto& data = mObject.GetNoun()->GetNonPlayerClassData();
		static const bool brainMobs = Config::GetBool(ConfigKey::CONFIG_AI_MOBS);
		if (!brainMobs) {
			// With AI_MOBS off, pets and summons keep the circle they had before the brain: the aggro
			// range, around an owner if any.
			const float circle = data ? data->GetAggroRange() : 0.f;
			const auto owner = mObject.GetOwnerObject();
			const auto& center = owner ? owner->GetPosition() : mObject.GetPosition();
			return circle > glm::distance(point, center) - radius;
		}
		const float circle = data ? PerceptionRadius(true, data->GetAggroRange(), data->GetAlertRange()) : PerceptionRadius(false, 0.f, 0.f);

		// A pet's circle goes with its owner (NonPlayerClass.playerPet). A hero's summon that is not
		// marked a pet keeps its owner's too, as before: PetTargeting walks Sage's saplings back to it.
		const auto owner = mObject.GetOwnerObject();
		const bool aroundOwner = owner && ((data && data->IsPet()) || IsHeroSummon(mObject));
		const glm::vec3 center = aroundOwner ? owner->GetPosition() : mObject.GetPosition();
		return TouchesCircle(center, circle, point, radius);
	}

	ObjectPtr AI::GetBestTarget() const {
		const auto& manager = mObject.GetObjectManager();
		if (!UsesBrain()) {
			const auto ids = GetAggroList();
			return ids.empty() ? nullptr : manager.Get(ids.front());
		}

		const auto lookup = [&manager](uint32_t id) -> std::optional<AggroCandidate> {
			const auto object = manager.Get(id);
			if (!object) {
				return std::nullopt;
			}
			return AggroCandidate {
				.hasBlackboard = object->HasAgentBlackboardData(),
				.targetable = object->IsTargetable(),
				.stealthed = object->GetStealthType() != StealthType::None,
				.combatant = object->HasCombatantData(),
				.intangible = object->GetAttributeValue(AttributeType::Intangible) > 0
			};
		};
		// Attribute 0x22 lets the agent see stealthed targets.
		const bool detectsStealth = mObject.GetAttributeValue(AttributeType::StealthDetection) > 0;
		const auto id = mAggro.BestTarget(lookup, detectsStealth);
		return id != 0 ? manager.Get(id) : nullptr;
	}

	void AI::AddAggro(uint32_t sourceId, float amount, uint32_t flags, std::string_view reason) {
		auto& game = mObject.GetGame();
		const auto source = mObject.GetObjectManager().Get(sourceId);
		const float increase = source ? source->GetAttributeValue(AttributeType::AggroIncrease) : 0.f;
		const float decrease = source ? source->GetAttributeValue(AttributeType::AggroDecrease) : 0.f;

		const bool listed = mAggro.Contains(sourceId);
		const auto stimulus = mAggro.Add(sourceId, amount, flags, increase, decrease, game.GetTime(), utils::random::get<float>(0.f, 1.f));
		if (!listed && mAggro.Contains(sourceId)) {
			game.GetLua().Trace(std::format("AGGRO object={} source={} threat={:.2f} reason={}{}",
				mObject.GetId(), sourceId, mAggro.Get(sourceId), reason, StimulusName(stimulus)));
			RefreshAttackers(sourceId);
		}
		React(stimulus);

		// INFERRED: an agent that first aggroes alerts its allies; the client has AlertObject and an
		// alertRange that only widens the perception circle, but nothing that calls the one with the other.
		if (stimulus == AggroStimulus::FirstAggro) {
			AlertAllies(sourceId);
		}
	}

	void AI::AlertObject(uint32_t sourceId, bool late) {
		const bool listed = mAggro.Contains(sourceId);
		const auto stimulus = late
			? mAggro.Alert(sourceId, mObject.GetGame().GetTime(), utils::random::get<float>(0.f, 1.f))
			: mAggro.Alert(sourceId);
		if (!listed && mAggro.Contains(sourceId)) {
			mObject.GetGame().GetLua().Trace(std::format("AGGRO object={} source={} threat={:.2f} reason=Alert{}",
				mObject.GetId(), sourceId, mAggro.Get(sourceId), StimulusName(stimulus)));
			RefreshAttackers(sourceId);
		}
		React(stimulus);
	}

	float AI::GetAggro(uint32_t sourceId) const {
		return mAggro.Get(sourceId);
	}

	void AI::IgnoreFirstAggro() {
		mAggro.IgnoreFirstAggro();
		mStimuli.Clear(AIStimulus::AggroReactions);
	}

	void AI::OverrideFirstAggro(uint32_t abilityId) {
		mFirstAggroOverride = abilityId;
	}

	void AI::SetAggroDelegate(uint32_t id) {
		mAggroDelegate = id;
	}

	uint32_t AI::GetAggroDelegate() const {
		return mAggroDelegate;
	}

	bool AI::IsStimulusActive(uint32_t mask) const {
		return mStimuli.IsActive(mask);
	}

	bool AI::IsAttacking(uint32_t sourceId) const {
		const bool alive = !mObject.HasCombatantData() || mObject.GetHealth() > 0;
		return UsesBrain() && alive && !mDead && !mObject.IsMarkedForDeletion() && mAggro.Contains(sourceId);
	}

	void AI::OnDamaged(const Object& attacker, float damage) {
		if (!UsesBrain() || damage <= 0 || &attacker == &mObject) {
			return;
		}

		// A drone's or a trap's damage counts for whoever it names (SetAggroDelegate; the client
		// copies that into the attacker's attribute snapshot, 0x9e3140).
		uint32_t sourceId = attacker.GetId();
		if (const auto* ai = attacker.GetAI(); ai && ai->GetAggroDelegate() != 0) {
			sourceId = ai->GetAggroDelegate();
		}

		// An ally's splash starts no fight.
		const auto source = mObject.GetObjectManager().Get(sourceId);
		if (!source || source->GetTeam() == mObject.GetTeam()) {
			return;
		}
		AddAggro(sourceId, damage, AggroFlags::Damage, "Damage");
	}

	void AI::TurnToward(const ObjectPtr& target) {
		if (mObject.HasLocomotionData()) {
			const auto& locomotion = mObject.GetLocomotionData();
			locomotion->SetFacing(target->GetPosition());
			// A walker's turn goes now, ahead of the cast's own packets (0x91 0x042 at where the server
			// has it). Left to the update it went after them, if at all, and mobs shot facing their walk.
			if (mObject.IsNpcWalker()) {
				mObject.GetGame().MoveObject(mObject.shared_from_this(), *locomotion);
			}
			return;
		}

		// A turret has no locomotion, so its own orientation turns it.
		const auto orientation = OrientationFromDirection(target->GetPosition() - mObject.GetPosition());
		if (orientation && AngleBetween(mObject.GetOrientation(), *orientation) > turnRadians) {
			mObject.SetOrientation(*orientation);
		}
	}

	void AI::TickWithoutGambits() {
		auto target = mTarget.lock();
		if (!target) {
			target = FindPlayerInAggroRange();
			if (!target) {
				return;
			}
			mTarget = target;
		}

		const auto& aidefinition = mObject.GetNoun()->GetAIDefinition();
		if (!aidefinition) {
			return;
		}

		// First time we see a target.
		if (!mFirstAggro) {
			Cast(aidefinition->GetFirstAggroAbility(), target, target->GetPosition());
			mFirstAggro = true;
		}

		// Not while it walks: the turn now reaches the clients (as a command), and it would end the walk.
		if (aidefinition->FaceTarget() && mObject.HasLocomotionData() && !mObject.GetLocomotionData()->IsWalking()) {
			mObject.GetLocomotionData()->SetFacing(target->GetPosition());
		}
	}

	ObjectPtr AI::FindPlayerInAggroRange() const {
		const auto& data = mObject.GetNoun()->GetNonPlayerClassData();
		if (!data) {
			// If we don't have class data then we cannot have a target.
			return nullptr;
		}

		const auto& objects = mObject.GetObjectManager().GetObjectsInRadius(BoundingSphere(mObject.GetPosition(), data->GetAggroRange()), { NounType::Creature });
		for (const auto& possibleTarget : objects) {
			if (possibleTarget->IsPlayerControlled()) {
				return possibleTarget;
			}
		}
		return nullptr;
	}

	bool AI::Cast(uint32_t abilityId, const ObjectPtr& target, const glm::vec3& position) {
		if (mObject.HasCooldown(abilityId)) {
			return false;
		}

		const auto& ability = mObject.GetGame().GetLua().GetAbility(abilityId);
		if (!ability) {
			return false;
		}
		return Cast(ability, target, position);
	}

	bool AI::Cast(const AbilityPtr& ability, const ObjectPtr& target, const glm::vec3& position) {
		// Before the script runs, as for players (Instance::UseAbility).
		mObject.GetGame().ReportCastStarted(mObject.GetId(), *ability);
		return ability->Tick(mObject.shared_from_this(), target, position, 1);
	}

	void AI::InitBrain() {
		const auto& noun = mObject.GetNoun();
		const auto& definition = noun ? noun->GetAIDefinition() : nullptr;
		if (!definition) {
			return;
		}

		mProfile = Profile(*definition);
		mAggro = AggroList(definition->GetAggroType());
		mSecondaryStart = RollSecondaryStart(mProfile.useSecondaryStart, utils::random::get<float>(0.f, 1.f));

		// An agent that starts invisible is created hidden. nBehavior_Invisible only hides it at its
		// first think, after the create has gone out, and the clients would see it until then. Only
		// for one the brain will run (a pet's owner is not known yet, so a pet class is left out), and
		// only if the scripts define the behavior, whose exit shows it again.
		if (!RunsGambits(mObject) || !IsCreatureTree() || IdleFor(mProfile, mSecondaryStart, false) != invisibleBehavior) {
			return;
		}
		if (const auto& data = noun->GetNonPlayerClassData(); data && data->IsPet()) {
			return;
		}
		const sol::state_view state(mObject.GetGame().GetLua().GetState());
		if (state[invisibleBehavior].get_type() != sol::type::table) {
			return;
		}
		mObject.SetVisible(false);
		mHiddenAtSpawn = true;
	}

	bool AI::IsCreatureTree() const {
		// 0x9d6860 gives the creature tree to nounType 0x06c27d00: every NPC and every hero.
		const auto& noun = mObject.GetNoun();
		return noun && noun->GetType() == NounType::Creature;
	}

	BrainProfile AI::Profile(const AIDefinition& definition) const {
		BrainProfile profile;
		profile.preAggroIdle = definition.GetPreAggroIdle();
		profile.secondaryPreAggroIdle = definition.GetSecondaryPreAggroIdle();
		profile.combatIdle = definition.GetCombatIdle();
		profile.passiveIdle = definition.GetPassiveIdle();
		profile.firstAggroAbility = definition.GetFirstAggroAbility();
		profile.secondaryFirstAggroAbility = definition.GetSecondaryFirstAggroAbility();
		profile.firstAlertAbility = definition.GetFirstAlertAbility();
		profile.subsequentAggroAbility = definition.GetSubsequentAggroAbility();
		profile.useSecondaryStart = definition.GetUseSecondaryStart();
		return profile;
	}

	void AI::Brain() {
		// The invisible idle takes over at once from the hiding done at creation, before anything
		// can reveal the agent: its exit is what shows it again.
		if (mHiddenAtSpawn) {
			mHiddenAtSpawn = false;
			mBehavior.Run(invisibleBehavior);
		}

		auto& game = mObject.GetGame();
		const auto now = game.GetTime();
		if (mNextThink == 0) {
			// A group spawned together does not all think on one update.
			mNextThink = now + mObject.GetId() % thinkMilliseconds;
		}
		if (now < mNextThink) {
			return;
		}
		const float elapsed = mLastThink != 0 ? static_cast<float>(now - mLastThink) / 1000.f : 0.f;
		mLastThink = now;
		mNextThink = now + thinkMilliseconds;

		// Without a definition there is no brain (0xa22a50), and the tree's wander fails without one.
		const auto& definition = mObject.GetNoun()->GetAIDefinition();
		if (!definition) {
			return;
		}

		mStimuli.Decay(elapsed);
		ForgetLostTargets();
		Perceive();

		const auto target = GetBestTarget();
		BrainState state;
		state.castRunning = HasRunningAgentCast();
		state.hasAggroed = mAggro.HasAggroed(now);
		state.hasTarget = target != nullptr;
		state.alwaysRun = definition->AlwaysRun();
		state.hasIdle = !IdleFor(mProfile, mSecondaryStart, state.hasAggroed).empty();
		state.creature = IsCreatureTree();

		const bool inCombat = state.hasTarget && state.hasAggroed;
		UpdateCombatState(inCombat ? target : nullptr, inCombat);

		// A reaction with nothing to cast is spent, and the next child gets this think.
		for (size_t pass = 0; pass <= AIStimuli::slotCount; ++pass) {
			state.stimuli = mStimuli.Active();
			switch (ChooseNode(state)) {
				case BrainNode::Death:
					return;

				case BrainNode::HoldCast:
					// The ability has the agent (node [2]): its idle ended when the cast began.
					mBehavior.Exit();
					return;

				case BrainNode::FirstAggroCast:
					mStimuli.Clear(AIStimulus::FirstAggro);
					if (CastReaction(FirstAggroAbilityFor(mProfile, mSecondaryStart, std::exchange(mFirstAggroOverride, 0)), target)) {
						return;
					}
					break;

				case BrainNode::FirstAlertCast:
					mStimuli.Clear(AIStimulus::FirstAlert);
					if (CastReaction(FirstAlertAbilityFor(mProfile, mSecondaryStart, std::exchange(mFirstAggroOverride, 0)), target)) {
						return;
					}
					break;

				case BrainNode::SubsequentAggroCast:
					mStimuli.Clear(AIStimulus::SubsequentAggro);
					if (CastReaction(mProfile.subsequentAggroAbility, target)) {
						return;
					}
					break;

				case BrainNode::Combat:
					Fight(*definition, target, inCombat);
					return;

				case BrainNode::Idle:
					mBehavior.Run(IdleFor(mProfile, mSecondaryStart, state.hasAggroed));
					return;

				case BrainNode::Wander:
					mBehavior.Run(wanderBehavior);
					return;

				case BrainNode::Rest:
				default:
					mBehavior.Exit();
					return;
			}
		}
	}

	void AI::Die() {
		// A corpse is in no fight, and those it fought lose an attacker.
		UpdateCombatState(nullptr, false);
		for (const auto id : mAggro.GetIds()) {
			RefreshAttackers(id);
		}

		// [1] HP 0 (0xa21160): nBehavior_Death, in the creature tree only. BehaviorRunner traces it
		// once if no script defines it.
		if (IsCreatureTree()) {
			mBehavior.Run(deathBehavior);
		}
	}

	void AI::ForgetLostTargets() {
		const auto& manager = mObject.GetObjectManager();
		const auto lost = mAggro.RemoveIf([&manager](uint32_t id) {
			const auto object = manager.Get(id);
			// A hero in the squad reserve is out of the world until it is deployed again.
			return !object || object->IsMarkedForDeletion() || object->IsInSquadReserve() ||
				(object->HasCombatantData() && object->GetHealth() <= 0);
		});

		for (const auto id : lost) {
			// Coming back (revived, deployed again) inside its trigger aggroes it again.
			std::erase(mInAggroRange, id);
			RefreshAttackers(id);
		}
	}

	void AI::Perceive() {
		// Approximate: the server made a trigger volume per NPC that called Aggro_Trigger (0xa22620,
		// 5 threat, flag 2) for each hostile entrant. No asset names it, so its size is INFERRED to be
		// the aggro range, and an entrant counts when its edge comes inside (as InPerceptionCircle).
		const auto& data = mObject.GetNoun()->GetNonPlayerClassData();
		const float range = data ? data->GetAggroRange() : 0.f;
		if (range <= 0) {
			mInAggroRange.clear();
			return;
		}

		const auto center = mObject.GetPosition();
		const auto objects = mObject.GetObjectManager().GetObjectsInRadius(BoundingSphere(center, range + footprintSlack), { NounType::Creature });

		std::vector<uint32_t> inside;
		for (const auto& object : objects) {
			if (object.get() == &mObject || !TouchesCircle(center, range, object->GetPosition(), object->GetFootprintRadius())) {
				continue;
			}

			const AggroEntrant entrant {
				.team = object->GetTeam(),
				.combatant = object->HasCombatantData(),
				.intangible = object->GetAttributeValue(AttributeType::Intangible) > 0,
				.alive = !object->IsMarkedForDeletion() && object->GetHealth() > 0,
				.heroSide = IsHero(*object) || IsHeroSummon(*object)
			};
			if (!IsAggroEntrant(mObject.GetTeam(), entrant)) {
				continue;
			}

			// The trigger fires as it comes in, not while it stays.
			const auto id = object->GetId();
			inside.push_back(id);
			if (std::find(mInAggroRange.begin(), mInAggroRange.end(), id) == mInAggroRange.end()) {
				AddAggro(id, AggroList::alertThreat, AggroFlags::Perceived, "Trigger Volume");
			}
		}
		mInAggroRange = std::move(inside);
	}

	void AI::AlertAllies(uint32_t sourceId) {
		if (!UsesBrain()) {
			return;
		}

		// INFERRED: the allies within the agent's alertRange, once (an alerted ally alerts no further).
		const auto& data = mObject.GetNoun()->GetNonPlayerClassData();
		const float range = data ? data->GetAlertRange() : 0.f;
		if (range <= 0) {
			return;
		}

		const auto center = mObject.GetPosition();
		for (const auto& object : mObject.GetObjectManager().GetObjectsInRadius(BoundingSphere(center, range + footprintSlack), { NounType::Creature })) {
			if (object.get() == &mObject || object->GetTeam() != mObject.GetTeam() || object->IsMarkedForDeletion() || object->GetHealth() <= 0) {
				continue;
			}
			if (!TouchesCircle(center, range, object->GetPosition(), object->GetFootprintRadius())) {
				continue;
			}
			// AlertObject itself leaves out an ally that does not aggro normally (aggroType 0).
			if (auto* ai = object->GetAI(); ai && ai->UsesBrain()) {
				ai->AlertObject(sourceId, true);
			}
		}
	}

	void AI::React(AggroStimulus stimulus) {
		switch (stimulus) {
			case AggroStimulus::FirstAggro:
				mStimuli.Post(AIStimulus::FirstAggro, AggroList::stimulusSeconds);
				break;

			case AggroStimulus::FirstAlert:
				mStimuli.Post(AIStimulus::FirstAlert, AggroList::stimulusSeconds);
				break;

			case AggroStimulus::SubsequentAggro:
				// Approximate: as long as the others.
				mStimuli.Post(AIStimulus::SubsequentAggro, AggroList::stimulusSeconds);
				break;

			default:
				break;
		}
	}

	void AI::UpdateCombatState(const ObjectPtr& target, bool inCombat) {
		if (!mObject.HasAgentBlackboardData()) {
			return;
		}

		const uint32_t id = target ? target->GetId() : 0;
		if (mObject.GetTargetId() == id && mObject.IsInCombat() == inCombat) {
			return;
		}
		mObject.SetTargetId(id);
		mObject.SetInCombat(inCombat);

		// Sent now, ahead of the turn, walk or cast this think makes: the clients take the target and
		// the combat speed from it (0x509a90, 0x9e49d0), and Darkspin's captures put it first.
		if (mObject.IsCreated()) {
			mObject.GetGame().SendObjectUpdate(mObject.shared_from_this());
		}
	}

	void AI::RefreshAttackers(uint32_t sourceId) const {
		// INFERRED: the client records each agent that lists a source (0x9e4610, blackboard +0x43c),
		// and mNumAttackers is only ever set by the server. It counts the live agents that fight it.
		const auto& manager = mObject.GetObjectManager();
		const auto source = manager.Get(sourceId);
		if (!source || !source->HasAgentBlackboardData()) {
			return;
		}

		uint32_t attackers = 0;
		for (const auto& object : manager.GetActiveObjects()) {
			if (const auto* ai = object->GetAI(); ai && ai->IsAttacking(sourceId)) {
				++attackers;
			}
		}
		if (source->GetNumAttackers() != attackers) {
			source->SetNumAttackers(attackers);
		}
	}

	bool AI::HasRunningAgentCast() const {
		auto& lua = mObject.GetGame().GetLua();
		const auto& running = lua.GetRunningCasts();
		const auto now = utils::get_milliseconds();
		for (const auto& entry : running.Of(mObject.GetId())) {
			if (!running.IsRunning(entry) || now - entry.thread->started_ms() > longestHoldMilliseconds) {
				continue;
			}

			const sol::table context = lua.GetCastContext(entry.thread);
			if (!context.valid()) {
				continue;
			}
			const sol::optional<sol::table> ability = context["ability"];
			const auto script = ability ? lua.GetAbility(ability->get_or<uint32_t>("id", 0)) : nullptr;
			if (script && script->RequiresAgent()) {
				return true;
			}
		}
		return false;
	}

	bool AI::CastReaction(uint32_t abilityId, const ObjectPtr& target) {
		if (abilityId == 0 || mObject.HasCooldown(abilityId)) {
			return false;
		}
		const auto& ability = mObject.GetGame().GetLua().GetAbility(abilityId);
		if (!ability) {
			return false;
		}

		// The cast takes the agent, so its idle ends first. That is how the client reveals a mob:
		// the ability's start ticks its tree (0x9e11aa), and nBehavior_Invisible's exit shows it as
		// the beam-in begins. The reaction turns the agent itself (FirstAggro_FaceTarget), or not
		// (FirstAggro_ActivateRobot), so the AI does not.
		mPursuit.Reset();
		mBehavior.Exit();
		Cast(ability, target, target ? target->GetPosition() : mObject.GetPosition());
		return true;
	}

	void AI::Fight(const AIDefinition& definition, const ObjectPtr& target, bool inCombat) {
		auto& game = mObject.GetGame();
		const GambitRunner runner(mObject, game.GetLua(), [target] { return target; });

		std::optional<GambitCast> cast;
		if (const auto* phase = CurrentPhase(definition)) {
			cast = runner.Choose(*phase, mGambit);
		}

		// Out of reach: walk up to the target, and cast once there. Straight at it, as MoveToRange
		// does: no spread for a mob.
		if (cast && !cast->inReach) {
			Pursue(*cast, runner.Range(*cast), 0.f);
			return;
		}
		// In reach where the server walked it: it casts now, even on its way.
		mPursuit.Reset();

		if (!cast || !game.PayForCast(mObject.shared_from_this(), cast->ability->GetId(), 1, 0).allowed) {
			// Between attacks, the combat idle (nodes [7]-[9]). A buffer that runs before it has a
			// target (alwaysRunAI) idles as the idle node would have it. The short tree has neither.
			if (!IsCreatureTree()) {
				mBehavior.Exit();
			} else if (inCombat) {
				mBehavior.Run(CombatIdleFor(mProfile));
			} else if (auto idle = IdleFor(mProfile, mSecondaryStart, mAggro.HasAggroed(game.GetTime())); !idle.empty()) {
				mBehavior.Run(idle);
			} else {
				mBehavior.Run(wanderBehavior);
			}
			return;
		}

		// The ability takes over the agent's movement, so the idle is left first: its exit step
		// stops the agent, which would undo the turn and the ability's own moves.
		mBehavior.Exit();
		if (definition.FaceTarget() && cast->target && cast->target.get() != &mObject) {
			TurnToward(cast->target);
		}
		if (cast->target && cast->target.get() != &mObject) {
			game.TraceReach(mObject.shared_from_this(), cast->target, cast->ability->GetId(), runner.Range(*cast));
		}
		Cast(cast->ability, cast->target, cast->position);
	}

	// Object
	Object::Object(ObjectManager& manager, uint32_t id, uint32_t noun) : mManager(manager), mId(id), mNounId(noun) {
		mNoun = NounDatabase::Instance().Get(mNounId);

		mBoundingBox.center = glm::vec3(0);
		mBoundingBox.extent = glm::vec3(1);
	}

	void Object::Initialize() {
		if (!mNoun) {
			return;
		}

		mAssetId = mNoun->GetAssetId();
		mTeam = mNoun->GetTeam();
		mMovementType = mNoun->GetMovementType();

		// BoundingBox stuff
		switch (mNoun->GetPresetExtents()) {
			case PresetExtents::None: {
				mBoundingBox = mNoun->GetBoundingBox();
				break;
			}

			// All others
			default: {
				break;
			}
		}

		if (mNoun->HasLocomotion()) {
			CreateLocomotionData();
		}

		// Mob data
		const auto& playerClassData = mNoun->GetPlayerClassData();
		const auto& npcClassData = mNoun->GetNonPlayerClassData();
		const auto& aiDefinition = mNoun->GetAIDefinition();
		if (playerClassData || npcClassData || aiDefinition) {
			CreateAgentBlackboardData();
		}

		if (mNoun->IsCreature()) {
			CreateCombatantData();
		}

		if (aiDefinition) {
			// Create "ai brain" (thats what they called it)
		}

		if (const auto& projectile = mNoun->GetProjectileData()) {
			const auto& otherCollision = projectile->GetOtherCollisionVolume();
			if (otherCollision) {
				switch (otherCollision->GetShape()) {
					case CollisionShape::Sphere:
						mBoundingBox.extent = glm::vec3(otherCollision->GetSphereRadius());
						break;

					case CollisionShape::Box:
						mBoundingBox.extent = otherCollision->GetBoxExtents() * 0.5f;
						break;
				}
			}
		}

		if (mNoun->IsPlayer()) {
			const auto& data = mNoun->GetPlayerClassData();
			if (!data) {
				return;
			}

			// Otherwise enemies can't use any abilities on you.
			SetTargetable(true);

			const auto& attributes = data->GetAttributes();
			if (attributes) {
				// Primary stats first, since the others grow with them (see StatShares).
				SetAttributeValue(AttributeType::Strength, attributes->GetBaseAttribute(ClassAttribute::Strength));
				SetAttributeValue(AttributeType::Dexterity, attributes->GetBaseAttribute(ClassAttribute::Dexterity));
				SetAttributeValue(AttributeType::Mind, attributes->GetBaseAttribute(ClassAttribute::Mind));

				SetStatShareBase(AttributeType::MaxHealth, attributes->GetBaseAttribute(ClassAttribute::Health));
				SetStatShareBase(AttributeType::MaxMana, attributes->GetBaseAttribute(ClassAttribute::Mana));
				SetStatShareBase(AttributeType::PhysicalDefense, attributes->GetBaseAttribute(ClassAttribute::PhysicalDefense));
				SetStatShareBase(AttributeType::EnergyDefense, attributes->GetBaseAttribute(ClassAttribute::EnergyDefense));
				SetStatShareBase(AttributeType::CriticalRating, attributes->GetBaseAttribute(ClassAttribute::Critical));
				// MagicalDefense is in the class data but has no attribute.

				SetHealth(GetMaxHealth());
				SetMana(GetMaxMana());

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::NonCombatSpeed); value > 0) {
					SetAttributeValue(AttributeType::NonCombatSpeed, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::CombatSpeed); value > 0) {
					SetAttributeValue(AttributeType::CombatSpeed, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::StealthDetection); value > 0) {
					SetAttributeValue(AttributeType::StealthDetection, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::MovementSpeedBuff); value > 0) {
					SetAttributeValue(AttributeType::MovementSpeedBuff, value);
				}

				mAttributes->SetWeaponDamage(data->GetWeaponMinDamage(), data->GetWeaponMaxDamage());
			}
		} else {
			// All nonplayer objects should have an AI object
			mAI = std::make_unique<AI>(*this);

			const auto& data = mNoun->GetNonPlayerClassData();
			if (!data) {
				return;
			}

			SetTargetable(data->IsTargetable());

			const auto& attributes = data->GetAttributes();
			if (attributes) {
				auto health = attributes->GetBaseAttribute(ClassAttribute::Health);
				if (health > 0) {
					// Zero leaves mobs as they are. Otherwise they survive being tested on in the real game.
					if (const auto testHealth = Config::GetU32(ConfigKey::CONFIG_TEST_MOB_HEALTH); testHealth > 0) {
						health = static_cast<decltype(health)>(testHealth);
					} else if (Config::GetBool(ConfigKey::CONFIG_ENEMY_SCALING)) {
						// The level's scaling, as the simulator works it out for an NPC when it runs as the
						// server (0x9e2d20). The client shows what is sent. Modifiers and elite affixes come
						// on top. Phylum is solo: one player.
						const auto& chain = GetGame().GetChainData();
						health = NpcScaling::MaxHealth(DifficultyTuning::Game(), health, chain.GetLevelIndex(), chain.GetStarLevel(),
							1, data->GetPlayerCountHealthScale());
					}

					SetAttributeValue(AttributeType::MaxHealth, health);
					SetHealth(GetMaxHealth());
				}

				auto mana = attributes->GetBaseAttribute(ClassAttribute::Mana);
				if (mana > 0) {
					SetAttributeValue(AttributeType::MaxMana, mana);
					SetMana(GetMaxMana());
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::Strength); value > 0) {
					SetAttributeValue(AttributeType::Strength, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::Dexterity); value > 0) {
					SetAttributeValue(AttributeType::Dexterity, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::Mind); value > 0) {
					SetAttributeValue(AttributeType::Mind, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::PhysicalDefense); value > 0) {
					SetAttributeValue(AttributeType::PhysicalDefense, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::MagicalDefense); value > 0) {
					// Unused
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::EnergyDefense); value > 0) {
					SetAttributeValue(AttributeType::EnergyDefense, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::Critical); value > 0) {
					SetAttributeValue(AttributeType::CriticalRating, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::NonCombatSpeed); value > 0) {
					SetAttributeValue(AttributeType::NonCombatSpeed, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::CombatSpeed); value > 0) {
					SetAttributeValue(AttributeType::CombatSpeed, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::StealthDetection); value > 0) {
					SetAttributeValue(AttributeType::StealthDetection, value);
				}

				if (auto value = attributes->GetBaseAttribute(ClassAttribute::MovementSpeedBuff); value > 0) {
					SetAttributeValue(AttributeType::MovementSpeedBuff, value);
				}
			}
		}
	}

	bool Object::IsCreature() const {
		return mNoun ? mNoun->IsCreature() : false;
	}

	void Object::MarkLevelScenery() {
		mLevelScenery = true;
		mAI.reset();
	}

	bool Object::MakeBreakable() {
		if (!mLevelScenery || GetMaxHealth() <= 0) {
			return false;
		}
		CreateCombatantData();
		SetHealth(GetMaxHealth());
		SetTargetable(true);
		mBreakable = true;
		return true;
	}

	void Object::OnActivate() {
		if (mPassiveAbility) {
			mPassiveAbility->Activate(shared_from_this());
		}
	}

	void Object::OnDeactivate() {
		if (mPassiveAbility) {
			mPassiveAbility->Deactivate(shared_from_this());
		}
	}

	void Object::OnTick(float deltaTime) {
		if (mLocomotionData) {
			mLocomotionData->Update(deltaTime);
		}

		if (mTickOverride != sol::nil) {
			mTickOverride.call<void>(mPassiveAbility, shared_from_this());
		} else if (mPassiveAbility) {
			mPassiveAbility->Tick(shared_from_this(), nullptr, glm::zero<glm::vec3>(), 1);
		}

		if (mAI) {
			mAI->OnTick();
		}
	}

	void Object::SetTickOverride(sol::protected_function func) {
		mTickOverride = func;
		mPassiveAbility = nullptr;
	}

	void Object::SetPassiveAbility(const AbilityPtr& ability) {
		mPassiveAbility = ability;
		if (mPassiveAbility) {
			mTickOverride = sol::nil;
		}
	}

	ObjectManager& Object::GetObjectManager() {
		return mManager;
	}

	const ObjectManager& Object::GetObjectManager() const {
		return mManager;
	}

	Instance& Object::GetGame() {
		return mManager.GetGame();
	}

	const Instance& Object::GetGame() const {
		return mManager.GetGame();
	}

	LuaThread* Object::GetLuaThread() const {
		return mLuaThread;
	}

	void Object::SetLuaThread(LuaThread* thread) {
		mLuaThread = thread;
	}

	bool Object::HasCombatantData() const {
		return static_cast<bool>(mCombatantData);
	}

	const std::unique_ptr<CombatantData>& Object::CreateCombatantData() {
		if (!mCombatantData) {
			mCombatantData = std::make_unique<CombatantData>();
			SetFlags(GetFlags() | Flags::UpdateCombatant);
		}
		return GetCombatantData();
	}

	const std::unique_ptr<CombatantData>& Object::GetCombatantData() const {
		return mCombatantData;
	}

	bool Object::HasInteractableData() const {
		return static_cast<bool>(mInteractableData);
	}

	const std::unique_ptr<InteractableData>& Object::CreateInteractableData() {
		if (!mInteractableData) {
			mInteractableData = std::make_unique<InteractableData>(shared_from_this());
			SetFlags(GetFlags() | Flags::UpdateInteractableData);
		}
		return GetInteractableData();
	}

	const std::unique_ptr<InteractableData>& Object::GetInteractableData() const {
		return mInteractableData;
	}

	bool Object::HasAttributeData() const {
		return static_cast<bool>(mAttributes);
	}

	const std::unique_ptr<Attributes>& Object::GetAttributeData() const {
		return mAttributes;
	}

	const AttributesPtr& Object::GetAttributeSnapshot() const {
		return mAttributeSnapshot;
	}

	void Object::SetAttributeSnapshot(const AttributesPtr& snapshot) {
		mAttributeSnapshot = snapshot;
	}

	bool Object::HasLootData() const {
		return static_cast<bool>(mLootData);
	}

	const std::unique_ptr<LootData>& Object::CreateLootData() {
		if (!mLootData) {
			mLootData = std::make_unique<LootData>(shared_from_this());
			SetFlags(GetFlags() | Flags::UpdateLootData);
		}
		return GetLootData();
	}

	const std::unique_ptr<LootData>& Object::GetLootData() const {
		return mLootData;
	}

	bool Object::HasLocomotionData() const {
		return static_cast<bool>(mLocomotionData);
	}

	const std::unique_ptr<Locomotion>& Object::CreateLocomotionData() {
		if (!mLocomotionData) {
			mLocomotionData = std::make_unique<Locomotion>(shared_from_this());
			SetFlags(GetFlags() | Flags::UpdateLocomotion);
		}
		return GetLocomotionData();
	}

	const std::unique_ptr<Locomotion>& Object::GetLocomotionData() const {
		return mLocomotionData;
	}

	bool Object::HasAgentBlackboardData() const {
		return static_cast<bool>(mAgentBlackboardData);
	}

	const std::unique_ptr<AgentBlackboard>& Object::CreateAgentBlackboardData() {
		if (!mAgentBlackboardData) {
			mAgentBlackboardData = std::make_unique<AgentBlackboard>(shared_from_this());
			SetFlags(GetFlags() | Flags::UpdateAgentBlackboardData);
		}
		return GetAgentBlackboardData();
	}

	const std::unique_ptr<AgentBlackboard>& Object::GetAgentBlackboardData() const {
		return mAgentBlackboardData;
	}

	const AI* Object::GetAI() const {
		return mAI.get();
	}

	AI* Object::GetAI() {
		return mAI.get();
	}

	void Object::OnRemoved() {
		if (mAI) {
			mAI->OnRemoved();
		}
	}

	uint64_t Object::GetAssetId() const {
		return mAssetId;
	}

	bool Object::SetGravityForce(float radius, float force, float forceForMover) {
		if (!mNoun || !mNoun->HasGravityData()) {
			return false;
		}
		mGravityForce = { radius, force, forceForMover };
		GetGame().OnGravityForceChanged(GetId());
		return true;
	}

	bool Object::TriggerFalseCollision() {
		if (!IsProjectile() || !HasLocomotionData()) {
			return false;
		}
		GetLocomotionData()->SetHasCollided(true);
		return true;
	}

	void Object::ForceClientUpdate() {
		mDataBits.set(ObjectDataBits::Position);
		mDataBits.set(ObjectDataBits::Orientation);
		mDataBits.set(ObjectDataBits::LinearVelocity);
		mDataBits.set(ObjectDataBits::AngularVelocity);
	}

	void Object::SetOverlayAnimationState(uint32_t state) {
		GetGame().SendAnimationState(shared_from_this(), state, true);
	}

	bool Object::IsVaporized() const {
		return HasCombatantData() && mCombatantData->mCorpseState == CorpseState::Vaporized;
	}

	void Object::SetOverrideMoveAnimationState(uint32_t state) {
		mOverrideMoveIdleAnimationState = state;
		mDataBits.set(ObjectDataBits::OverrideMoveIdleAnimationState);
	}

	void Object::SetAssetId(uint64_t assetId) {
		mAssetId = assetId;
	}

	const NounPtr& Object::GetNoun() const {
		return mNoun;
	}

	uint32_t Object::GetId() const {
		return mId;
	}

	uint32_t Object::GetNounId() const {
		return mNounId;
	}

	NounType Object::GetType() const {
		return mNoun ? mNoun->GetType() : NounType::None;
	}

	NpcType Object::GetNpcType() const {
		if (mNoun) {
			const auto& npcData = mNoun->GetNonPlayerClassData();
			if (npcData) {
				return npcData->GetType();
			}
		}
		return NpcType::Invalid;
	}

	const glm::vec3& Object::GetPosition() const {
		return mBoundingBox.center;
	}

	void Object::SetPosition(const glm::vec3& position) {
		SetPositionSimulated(position);
		mDataBits.set(ObjectDataBits::Position);
	}

	void Object::SetPositionSimulated(const glm::vec3& position) {
		bool dirty = position != mBoundingBox.center;
		mBoundingBox.center = position;
		if (dirty) {
			SetDirty(true);
		}
	}

	const glm::quat& Object::GetOrientation() const {
		return mOrientation;
	}

	void Object::SetOrientation(const glm::quat& orientation) {
		mOrientation = orientation;
		mDataBits.set(ObjectDataBits::Orientation);
	}

	void Object::SetOrientationSimulated(const glm::quat& orientation) {
		mOrientation = orientation;
	}

	const glm::vec3& Object::GetLinearVelocity() const {
		return mLinearVelocity;
	}

	void Object::SetLinearVelocity(const glm::vec3& velocity) {
		mLinearVelocity = velocity;
		mDataBits.set(ObjectDataBits::LinearVelocity);
	}

	const glm::vec3& Object::GetAngularVelocity() const {
		return mAngularVelocity;
	}

	void Object::SetAngularVelocity(const glm::vec3& velocity) {
		mAngularVelocity = velocity;
		mDataBits.set(ObjectDataBits::AngularVelocity);
	}

	const BoundingBox& Object::GetBoundingBox() const {
		return mBoundingBox;
	}

	const glm::vec3& Object::GetExtent() const {
		return mBoundingBox.extent;
	}

	void Object::SetExtent(const glm::vec3& extent) {
		bool dirty = extent != mBoundingBox.extent;
		mBoundingBox.extent = glm::abs(extent);
		if (dirty) {
			SetDirty(true);
		}
	}

	uint32_t Object::GetCreatureType() const {
		if (!mNoun) {
			return 0;
		}
		if (const auto& playerClass = mNoun->GetPlayerClassData()) {
			return playerClass->GetCreatureType();
		}
		if (const auto& nonPlayerClass = mNoun->GetNonPlayerClassData()) {
			return nonPlayerClass->GetCreatureType();
		}
		return 0;
	}

	float Object::GetFootprintRadius() const {
		return mNoun ? GetNounFootprintRadius(*mNoun) * GetScale() : 0.f;
	}

	float Object::GetNounFootprintRadius(const Noun& noun) {
		const auto& [extent, scale] = Noun::GetExtents(noun.GetPresetExtents());
		if (scale == 0) {
			const auto& bBox = noun.GetBoundingBox();

			auto min = bBox.GetMin();
			auto max = bBox.GetMax();

			return glm::length(glm::min(glm::abs(min), glm::abs(max)));
		}
		return glm::sqrt(glm::dot(extent.x, extent.x) * 2) * 0.5f;
	}

	float Object::GetBodyRadius() const {
		float result = 0;
		if (mNoun) {
			const auto& [extent, scale] = Noun::GetExtents(mNoun->GetPresetExtents());
			if (scale == 0) {
				const auto size = mNoun->GetBoundingBox().GetSize();
				result = std::min(size.x, size.y) * 0.5f;
			} else {
				result = extent.x * 0.5f;
			}
		}

		return result * GetScale();
	}

	glm::vec3 Object::GetCenterPoint() const {
		glm::vec3 center(0, 0, 1);
		if (mNoun) {
			const auto& [extent, scale] = Noun::GetExtents(mNoun->GetPresetExtents());
			if (scale == 0) {
				center.z = mNoun->GetBoundingBox().GetMax().z;
			} else {
				center.z = extent.z;
			}
		}

		center = GetPosition() + GetScale() * center * 0.5f;
		return std::move(center);
	}

	float Object::GetCurrentSpeed() const {
		auto speed = mLinearVelocity;
		if (mMovementType != MovementType::Default && HasAttributeData()) {
			speed *= GetAttributeValue(AttributeType::MovementSpeedBuff) + 1.0f;
		}
		return glm::length(speed);
	}

	float Object::GetModifiedMovementSpeed() const {
		if (!HasAttributeData()) {
			return 0;
		}

		AttributeType attribute = AttributeType::NonCombatSpeed;
		if (IsInCombat()) { // || GetGame().GetType() == GameType::Arena
			attribute = AttributeType::CombatSpeed;
		}

		// As the client walks it: the buff is a fraction on top (read in game: 8.2 plain, 24.8 with
		// Wild Charge's buff). Multiplied by the bare buff, an object with none read 0.
		return GetAttributeValue(attribute) * (1.f + GetAttributeValue(AttributeType::MovementSpeedBuff));
	}

	float Object::GetWalkSpeed() const {
		// No fallback to the bare speed attribute any more: it was for a pet whose speed read 0 when the
		// buff multiplied the speed alone (fixed since), and it walked a creature slowed by 100% on the
		// server while its client held it.
		return std::max(GetModifiedMovementSpeed(), 0.f);
	}

	bool Object::HasWalkSpeed() const {
		return HasAttributeData() &&
			(GetAttributeValue(AttributeType::NonCombatSpeed) > 0 || GetAttributeValue(AttributeType::CombatSpeed) > 0);
	}

	bool Object::IsNpcWalker() const {
		// Not a hero of a player class either: in play every one is player controlled, and the hero
		// sweep's uncontrolled heroes keep being moved as before.
		return !IsHero(*this) && !IsProjectile() && mMovementType == MovementType::Pathfinding && mLocomotionData != nullptr;
	}

	// Physics
	std::vector<ObjectPtr> Object::GetCollidingObjectsWith(const CollisionVolume& collisionVolume, const std::vector<NounType>& types) const {
		static thread_local BoundingSphere localSphere {};
		static thread_local BoundingBox localBox {};

		std::vector<ObjectPtr> result;
		switch (collisionVolume.GetShape()) {
			case CollisionShape::Sphere: {
				localSphere.center = mBoundingBox.center;
				localSphere.radius = collisionVolume.GetSphereRadius();
				result = mManager.GetObjectsInRadius(localSphere, types);

				// Line of sight for sphere
				break;
			}

			case CollisionShape::Box: {
				localBox.center = mBoundingBox.center;
				localBox.extent = collisionVolume.GetBoxExtents();
				result = mManager.GetObjectsInRegion(localBox, types);

				// Line of sight for box
				break;
			}
		}

		return result;
	}

	// The noun decides, because a lob only gets its movement type once it is thrown.
	bool Object::IsProjectile() const {
		return mNoun && mNoun->GetProjectileData();
	}

	bool Object::IsColliding() const {
		if (!mNoun) {
			return false;
		}

		const auto& projectile = mNoun->GetProjectileData();
		if (!projectile) {
			return false;
		}

		const auto& otherCollision = projectile->GetOtherCollisionVolume();
		if (!otherCollision) {
			return false;
		}

		return !GetCollidingObjectsWith(*otherCollision, {}).empty();
	}

	// Effects
	uint8_t Object::AddEffect(uint32_t effect, uint8_t* evicted, uint32_t* evictedEffect) {
		if (evicted) {
			*evicted = 0;
		}
		if (evictedEffect) {
			*evictedEffect = 0;
		}
		if (effect == 0) {
			return 0;
		}

		if (!mEffects) {
			mEffects = std::make_unique<EffectList>();
		}
		return mEffects->Add(effect, evicted, evictedEffect);
	}

	uint8_t Object::RemoveEffect(uint32_t effect) {
		return mEffects ? mEffects->Remove(effect) : 0;
	}

	bool Object::RemoveEffectByIndex(uint8_t index) {
		if (mEffects) {
			return mEffects->RemoveByIndex(index);
		}
		return false;
	}

	// Cooldown
	bool Object::HasCooldown(uint32_t abilityId) const {
		return mCooldowns.IsCooling(abilityId, GetGame().GetTime());
	}

	float Object::GetAbilityAttributeValue(const Ability& ability) const {
		// An ability without its own scaling attribute scales with the caster's primary one.
		auto scalingAttribute = utils::enum_wrapper { ability.GetScalingAttribute() };
		if (scalingAttribute.value() == decltype(scalingAttribute)().bnot().value()) {
			scalingAttribute = static_cast<AttributeType>(GetPrimaryAttribute());
		}
		return GetAttributeValue(scalingAttribute);
	}

	// Properties
	float Object::GetAttributeValue(uint8_t idx) const {
		if (mAttributes) {
			return mAttributes->GetValue(idx);
		}
		return 0.f;
	}

	float Object::GetAttributeValue(AttributeType type) const {
		return GetAttributeValue(static_cast<uint8_t>(type));
	}

	void Object::SetAttributeValue(uint8_t idx, float value) {
		if (!mAttributes) {
			mAttributes = std::make_unique<Attributes>();
			mAttributes->SetOwnerObject(shared_from_this());
		}
		if (mAttributeStack.Has(idx)) {
			mAttributeStack.SetBase(idx, value);
			value = mAttributeStack.Resolve(idx);
		}

		mAttributes->SetValue(idx, value);
		SetFlags(GetFlags() | Flags::UpdateAttributes);

		if (!mStatShareBases.empty()) {
			RefreshStatShares(static_cast<AttributeType>(idx));
		}
	}

	void Object::SetAttributeValue(AttributeType type, float value) {
		SetAttributeValue(static_cast<uint8_t>(type), value);
	}

	namespace {
		const StatShares& GameStatShares() {
			static const StatShares shares(MagicNumbers::Game());
			return shares;
		}
	}

	void Object::SetStatShareBase(AttributeType derived, float classBase) {
		const auto share = GameStatShares().For(derived);
		if (!share) {
			SetAttributeValue(derived, classBase);
			return;
		}
		mStatShareBases[derived] = classBase;
		SetAttributeValue(derived, StatShares::Value(*share, classBase, GetAttributeValue(share->primary)));
	}

	void Object::RefreshStatShares(AttributeType primary) {
		for (const auto& share : GameStatShares().All()) {
			if (share.primary != primary) {
				continue;
			}
			if (const auto it = mStatShareBases.find(share.derived); it != mStatShareBases.end()) {
				SetAttributeValue(share.derived, StatShares::Value(share, it->second, GetAttributeValue(primary)));
			}
		}
	}

	uint32_t Object::AddAttributeChange(uint8_t idx, float value, AttributeOp op) {
		const auto handle = mAttributeStack.Add(idx, value, op, GetAttributeValue(idx));
		SetAttributeValue(idx, mAttributeStack.GetBase(idx));
		return handle;
	}

	float Object::GetUnbuffedAttributeValue(AttributeType type) const {
		// A stat worked out from a primary stat (a hero's health from Strength) comes from the
		// unbuffed primary, or a Strength buff at summon time would stay in the pet's health.
		if (const auto it = mStatShareBases.find(type); it != mStatShareBases.end()) {
			if (const auto share = GameStatShares().For(type)) {
				return StatShares::Value(*share, it->second, GetUnbuffedAttributeValue(share->primary));
			}
		}

		const auto idx = static_cast<uint8_t>(type);
		return mAttributeStack.Has(idx) ? mAttributeStack.GetBase(idx) : GetAttributeValue(idx);
	}

	void Object::MirrorBaseAttributes(const ObjectPtr& source) {
		// The client mirrors onto summons only, never onto a hero (0x9e2e70).
		const auto& data = mNoun ? mNoun->GetNonPlayerClassData() : nullptr;
		const auto& shares = data ? data->GetAttributes() : nullptr;
		if (!source || !shares) {
			return;
		}

		const float health = GetHealth();
		const float oldMaxHealth = GetMaxHealth();
		const float petHealth = source->GetAttributeValue(AttributeType::PetHealth);
		for (const auto& stat : AttributeMirror::stats) {
			const float value = AttributeMirror::Value(stat, shares->GetBaseAttribute(stat.share), source->GetUnbuffedAttributeValue(stat.type), petHealth);
			SetAttributeValue(stat.type, value);
		}
		SetHealth(AttributeMirror::Health(health, oldMaxHealth, GetMaxHealth()));
	}

	void Object::RemoveAttributeChange(uint32_t handle) {
		if (const auto idx = mAttributeStack.Remove(handle)) {
			// Resolve gives the base back once no changes are left.
			SetAttributeValue(*idx, mAttributeStack.Has(*idx) ? mAttributeStack.GetBase(*idx) : mAttributeStack.Resolve(*idx));
		}
	}

	PrimaryAttribute Object::GetPrimaryAttribute() const {
		if (mNoun) {
			const auto& playerClassData = mNoun->GetPlayerClassData();
			if (playerClassData) {
				return playerClassData->GetPrimaryAttribute();
			}
		}
		return PrimaryAttribute::Invalid;
	}

	float Object::GetPrimaryAttributeValue() const {
		switch (GetPrimaryAttribute()) {
			case PrimaryAttribute::Strength: return GetAttributeValue(AttributeType::Strength);
			case PrimaryAttribute::Dexterity: return GetAttributeValue(AttributeType::Dexterity);
			case PrimaryAttribute::Mind: return GetAttributeValue(AttributeType::Mind);
		}
		return 0.f;
	}

	float Object::GetHealth() const {
		if (HasCombatantData()) {
			return mCombatantData->mHitPoints;
		}
		return 0.f;
	}

	float Object::GetMaxHealth() const {
		if (mAttributes) {
			return mAttributes->GetValue(AttributeType::MaxHealth);
		}
		return 100.f;
	}

	void Object::SetHealth(float newHealth) {
		if (HasCombatantData()) {
			mCombatantData->mHitPoints = std::max<float>(0, std::min<float>(newHealth, GetMaxHealth()));
			SetFlags(GetFlags() | Flags::UpdateCombatant);
		}
	}

	void Object::Kill() {
		if (!HasCombatantData() || GetHealth() <= 0) {
			return;
		}

		SetHealth(0);
		GetGame().OnObjectDeath(shared_from_this(), false, false);
	}

	float Object::GetMana() const {
		if (HasCombatantData()) {
			return mCombatantData->mManaPoints;
		}
		return 0.f;
	}

	float Object::GetMaxMana() const {
		if (mAttributes) {
			return mAttributes->GetValue(AttributeType::MaxMana);
		}
		return 100.f;
	}

	void Object::SetMana(float newMana) {
		if (HasCombatantData()) {
			mCombatantData->mManaPoints = std::max<float>(0, std::min<float>(newMana, GetMaxMana()));
			SetFlags(GetFlags() | Flags::UpdateCombatant);
		}
	}

	ObjectPtr Object::GetOwnerObject() const {
		return mOwnerObject.lock();
	}

	void Object::SetOwnerObject(const ObjectPtr& object) {
		mOwnerObject = object;
		mDataBits.set(ObjectDataBits::OwnerId);
	}

	uint32_t Object::GetSpawnModifier() const {
		return mSpawnModifier;
	}

	void Object::SetSpawnModifier(uint32_t modifierId) {
		mSpawnModifier = modifierId;
	}

	uint64_t Object::GetAnimationScriptStart() const {
		return mAnimationScriptStart;
	}

	void Object::SetAnimationScriptStart(uint64_t startedMs) {
		mAnimationScriptStart = startedMs;
	}

	uint32_t Object::GetInputSyncStamp() const {
		return mInputSyncStamp;
	}

	void Object::SetInputSyncStamp(uint32_t inputSyncStamp) {
		mInputSyncStamp = inputSyncStamp;
		mDataBits.set(ObjectDataBits::InputSyncStamp);
	}

	uint32_t Object::GetInteractableState() const {
		return mInteractableState;
	}

	void Object::SetInteractableState(uint32_t interactableState) {
		mInteractableState = interactableState;
		mDataBits.set(ObjectDataBits::InteractableState);
	}

	uint32_t Object::GetMarkerId() const {
		return mMarkerId;
	}

	void Object::SetMarkerId(uint32_t markerId) {
		mMarkerId = markerId;
		mDataBits.set(ObjectDataBits::MarkerId);
	}

	float Object::GetScale() const {
		return mScale;
	}

	void Object::SetScale(float scale) {
		mScale = scale;
		mDataBits.set(ObjectDataBits::Scale);
	}

	uint8_t Object::GetTeam() const {
		return mTeam;
	}

	void Object::SetTeam(uint8_t team) {
		mTeam = team;
		mDataBits.set(ObjectDataBits::Team);
	}

	MovementType Object::GetMovementType() const {
		return mMovementType;
	}

	void Object::SetMovementType(MovementType movementType) {
		mMovementType = movementType;
		mDataBits.set(ObjectDataBits::MovementType);
	}

	PlayerPtr Object::GetPlayer() const {
		return mManager.GetGame().GetPlayerByIndex(mPlayerIndex);
	}

	uint8_t Object::GetPlayerIndex() const {
		return mPlayerIndex;
	}

	void Object::SetPlayerIndex(uint8_t playerIndex) {
		mPlayerIndex = playerIndex;
		mbPlayerControlled = mPlayerIndex < 0xFF;
		mDataBits.set(ObjectDataBits::PlayerIndex);
		mDataBits.set(ObjectDataBits::PlayerControlled);
	}

	uint8_t Object::GetSourcePlayerIndex() const {
		const auto& data = mNoun ? mNoun->GetNonPlayerClassData() : nullptr;
		const auto owner = GetOwnerObject();
		return NpcScaling::SourcePlayerIndex(mbPlayerControlled, mPlayerIndex, data && data->IsPet(),
			owner ? std::optional<uint8_t>(owner->GetPlayerIndex()) : std::nullopt);
	}

	bool Object::IsPlayerControlled() const {
		return mbPlayerControlled;
	}

	bool Object::IsImmobilized() const {
		return GetAttributeValue(AttributeType::Immobilized) > 0;
	}

	bool Object::HasCollision() const {
		return mbHasCollision;
	}

	void Object::SetHasCollision(bool collision) {
		mbHasCollision = collision;
		mDataBits.set(ObjectDataBits::HasCollision);
	}

	bool Object::IsBodyCollidable() const {
		return mBodyCollidable && !(HasCombatantData() && GetHealth() <= 0);
	}

	bool Object::IsVisible() const {
		return mVisible;
	}

	void Object::SetVisible(bool visible) {
		mVisible = visible;
		mDataBits.set(ObjectDataBits::Visible);
	}

	bool Object::IsDirty() const {
		return mFlags & Flags::Dirty;
	}

	void Object::SetDirty(bool dirty) {
		if (dirty) {
			SetFlags(GetFlags() | Flags::Dirty);
		} else {
			SetFlags(GetFlags() & ~Flags::Dirty);
		}
	}

	bool Object::IsMarkedForDeletion() const {
		return mFlags & Flags::MarkedForDeletion;
	}

	void Object::MarkForDeletion() {
		mManager.MarkForDeletion(shared_from_this());
		SetFlags(GetFlags() | Flags::MarkedForDeletion);
	}

	// Combatant functions
	bool Object::IsOverdriveCharged() const {
		if (IsPlayerControlled()) {
			const auto& player = GetPlayer();
			return player ? player->IsOverdriveCharged() : false;
		}
		return false;
	}

	DamageResult Object::TakeDamage(
		const AttributesPtr& attackerAttributes,
		const std::tuple<float, float>& damageRange,
		DamageType damageType, DamageSource damageSource, float damageCoefficient,
		Descriptors descriptors, float damageMultiplier, const glm::vec3& direction
	) {
		DamageResult result;
		const auto descriptorFlags = utils::enum_wrapper { descriptors };
		const auto& numbers = MagicNumbers::Game();

		// Whether it lands at all
		HitDefense defense;
		defense.physicalDefense = GetAttributeValue(AttributeType::PhysicalDefense);
		defense.energyDefense = GetAttributeValue(AttributeType::EnergyDefense);
		defense.immune = GetAttributeValue(AttributeType::Immune) > 0;
		result.outcome = HitRoll::Roll(
			damageSource == DamageSource::Physical, descriptorFlags.test(Descriptors::IsDoT), defense,
			GetRatingPerPercent(), numbers.dodgePercentCap, numbers.resistPercentCap, utils::random::get<float>(0.f, 1.f)
		);
		if (result.outcome != HitOutcome::Hit) {
			return result;
		}

		// How hard. The range already has the attacker's side (ScaleForAttacker).
		float damage = utils::random::get<float>(std::get<0>(damageRange), std::get<1>(damageRange));
		damage *= std::max(0.f, damageMultiplier);

		result.critical = CheckCritical(attackerAttributes);
		if (result.critical) {
			damage *= HitRoll::CriticalMultiplier(numbers.criticalDamageBonus, attackerAttributes->GetValue(AttributeType::CriticalDamageIncrease));
		}

		// Reductions are fractions (a full physical shield sets 1). Approximate: each one
		// takes its share of what is left.
		auto reduce = [&damage, this](AttributeType attribute) {
			damage *= 1.f - std::clamp(GetAttributeValue(attribute), 0.f, 1.f);
		};
		reduce(AttributeType::DamageReduction);
		reduce(damageSource == DamageSource::Physical ? AttributeType::PhysicalDamageReduction : AttributeType::EnergyDamageReduction);
		if (descriptorFlags.test(Descriptors::IsAoE)) {
			reduce(AttributeType::AoEResistance);
		}

		result.landed = true;
		result.damage = damage;
		if (damage > 0) {
			// Only the hit that kills runs the death, not later ones on the corpse (a damage over time).
			const bool wasAlive = GetHealth() > 0;
			SetHealth(GetHealth() - damage);
			// Threat for the attacker, before a killing blow's death: its allies still hear of it.
			if (mAI && attackerAttributes) {
				if (const auto attacker = attackerAttributes->GetOwnerObject()) {
					mAI->OnDamaged(*attacker, damage);
				}
			}
			if (wasAlive && GetHealth() <= 0) {
				// The killer goes to the objectives' Death event (GUID slot 2).
				const auto killer = attackerAttributes ? attackerAttributes->GetOwnerObject() : nullptr;
				// The hit's bits as the script's caller keeps them on the victim (nGameObject.TakeDamage), so the
				// death animation sent now is the one SetAnimationStateToDeath picks later.
				GetGame().OnObjectDeath(shared_from_this(), result.critical, false, killer ? killer->GetId() : 0,
					HitDescriptors::Of(result.critical, damageSource, damageType, descriptors, false));
			}
		}
		return result;
	}

	std::tuple<float, float> ScaleForAttacker(const Instance& game,
		const Object* attacker, const AttributesPtr& snapshot, const std::tuple<float, float>& range,
		DamageType type, DamageSource source, float coefficient, Descriptors descriptors
	) {
		if (!snapshot && !attacker) {
			return range;
		}

		const auto value = [&](AttributeType attribute) {
			return snapshot ? snapshot->GetValue(attribute) : attacker->GetAttributeValue(attribute);
		};

		AttackerBonuses bonuses;
		bonuses.damageBuff = value(AttributeType::DamageBuff);
		bonuses.typeDamage = {
			value(AttributeType::TechnologyTypeDamage), value(AttributeType::SpacetimeTypeDamage),
			value(AttributeType::LifeTypeDamage), value(AttributeType::ElementsTypeDamage),
			value(AttributeType::SupernaturalTypeDamage)
		};
		bonuses.projectileDamage = value(AttributeType::ProjectileDamageIncrease);
		bonuses.energyDamageBuff = value(AttributeType::EnergyDamageBuff);
		bonuses.areaDamage = value(AttributeType::AoEDamage);
		bonuses.damageOverTimeIncrease = value(AttributeType::DoTDamageDoneIncrease);
		bonuses.directAttackPercent = value(AttributeType::DirectAttackDamagePercent);
		bonuses.physicalDamageDone = value(AttributeType::PhysicalDamageDoneIncrease);
		bonuses.physicalDamageByAbility = value(AttributeType::PhysicalDamageDoneByAbilityIncrease);
		bonuses.energyDamageDone = value(AttributeType::EnergyDamageDoneIncrease);
		bonuses.energyDamageByAbility = value(AttributeType::EnergyDamageDoneByAbilityIncrease);
		bonuses.physicalDefense = value(AttributeType::PhysicalDefense);
		bonuses.energyDefense = value(AttributeType::EnergyDefense);
		bonuses.defenseBoostBasicDamage = value(AttributeType::DefenseBoostBasicDamage);
		bonuses.directAttackDamage = value(AttributeType::DirectAttackDamage);

		float scale = 1.f;
		if (attacker && coefficient != 0.f) {
			std::optional<AttributeType> primary;
			switch (attacker->GetPrimaryAttribute()) {
				case PrimaryAttribute::Strength: primary = AttributeType::Strength; break;
				case PrimaryAttribute::Dexterity: primary = AttributeType::Dexterity; break;
				case PrimaryAttribute::Mind: primary = AttributeType::Mind; break;
				default: break;
			}
			if (primary) {
				scale = AttackerDamage::PrimaryScale(value(*primary), MagicNumbers::Game().primaryAttributeIgnoreAmount, coefficient);
			}
		}

		const auto flags = static_cast<uint32_t>(descriptors);
		scale *= AttackerDamage::Multiplier(bonuses, flags, type, source);
		const float direct = AttackerDamage::DirectAttack(bonuses, flags);
		const auto scaled = [&](float amount) {
			return std::max(0.f, amount * scale + direct);
		};

		// An enemy's hit grows with the level, last, as the native heal grows an NPC's heal (0x9e5d10
		// -> 0x9e5a20). INFERRED: the client has no damage code (NpcScaling::ScalesHit). Whose hit it
		// is: the snapshot's source player, kept from when it was taken (0x9e3140), else the
		// attacker's. A hero's pet counts for its owner.
		float level = 1.f;
		if (Config::GetBool(ConfigKey::CONFIG_ENEMY_SCALING)) {
			const uint8_t sourcePlayer = snapshot ? snapshot->GetSourcePlayerIndex() : attacker->GetSourcePlayerIndex();
			if (NpcScaling::ScalesHit(sourcePlayer, descriptors)) {
				const auto& chain = game.GetChainData();
				level = NpcScaling::DamageMultiplier(DifficultyTuning::Game(), chain.GetLevelIndex(), chain.GetStarLevel());
			}
		}
		return { scaled(std::get<0>(range)) * level, scaled(std::get<1>(range)) * level };
	}

	CombatEventFlags CombatFlagsFor(const DamageResult& result, bool killed) {
		switch (result.outcome) {
			case HitOutcome::Dodged: return CombatEventFlags::Dodge;
			case HitOutcome::Resisted: return CombatEventFlags::Resist;
			case HitOutcome::Immune: return CombatEventFlags::Immune;
			default: break;
		}

		using Flags = utils::enum_helper<CombatEventFlags>;
		auto flags = CombatEventFlags::None;
		if (result.damage > 0) {
			flags = Flags::bor(flags, CombatEventFlags::Damage);
			if (killed) {
				flags = Flags::bor(flags, CombatEventFlags::KillingBlow);
			}
		}
		if (result.critical) {
			flags = Flags::bor(flags, CombatEventFlags::Critical);
		}
		return flags;
	}

	float Object::GetRatingPerPercent() const {
		return DifficultyTuning::Game().GetRatingConversion(GetGame().GetChainData().GetLevelIndex());
	}

	std::tuple<float, bool> Object::Heal(
		const AttributesPtr& attackerAttributes,
		const std::tuple<float, float>& healRange,
		float healCoefficient,
		Descriptors descriptors,
		bool allowMultipliers,
		bool ignoreCritical
	) {
		if (!HasCombatantData()) {
			return { 0.f, false };
		}

		float value = utils::random::get<float>(std::get<0>(healRange), std::get<1>(healRange));
		bool critical = false;

		if (allowMultipliers) {
			float multiplier = 1.f;

			uint8_t attackerPlayerIndex = 0xFF;
			if (attackerAttributes) {
				const auto& attackerOwner = attackerAttributes->GetOwnerObject();
				if (attackerOwner) {
					attackerPlayerIndex = attackerOwner->GetPlayerIndex();
					if (attackerPlayerIndex != 0xFF) {
						healCoefficient *= attackerOwner->GetPrimaryAttributeValue() - MagicNumbers::Game().primaryAttributeIgnoreAmount;
					}
				}

				multiplier += attackerAttributes->GetValue(AttributeType::HealIncrease);
				if (utils::enum_helper<Descriptors>::test(descriptors, Descriptors::IsHoT)) {
					multiplier += attackerAttributes->GetValue(AttributeType::HoTDoneIncrease);
				}
			}

			value *= multiplier * (healCoefficient + 1.f);
			// An NPC's heal, or one with no healer, grows with the level and the player count, before
			// the critical roll (0x9e5d10 -> 0x9ce9b0, 0x9e5a20). The snapshot's source player decides,
			// so a hero's pet heals as its owner would. Phylum is solo: one player.
			const uint8_t sourcePlayer = attackerAttributes ? attackerAttributes->GetSourcePlayerIndex() : 0xFF;
			if (sourcePlayer == 0xFF && Config::GetBool(ConfigKey::CONFIG_ENEMY_SCALING)) {
				const auto& chain = GetGame().GetChainData();
				value *= NpcScaling::HealPlayerFactor(1) *
					NpcScaling::DamageMultiplier(DifficultyTuning::Game(), chain.GetLevelIndex(), chain.GetStarLevel());
			}
			if (!ignoreCritical) {
				critical = CheckCritical(attackerAttributes);
				if (critical) {
					value *= MagicNumbers::Game().criticalDamageBonus;
				}
			}
		}

		value *= 1.f - GetAttributeValue(AttributeType::HealingReduction);

		float maxHealth = GetMaxHealth();
		float health = GetHealth();

		SetHealth(health + value);
		if (value > 0) {


// Check if we should resurrect.
if (health <= 0) {
	// SendResurrectEvent();
	OnResurrect();
}
		}

		float remainder = std::max<float>(0.f, health - maxHealth);
		if (remainder > 0 && GetPlayerIndex() != 0xFF) {
			DistributeDamageAmongSquad(remainder);
		}

		return { value, critical };
	}

	bool Object::CheckCritical(const AttributesPtr& attackerAttributes) const {
		if (!attackerAttributes) {
			return false;
		}

		if (attackerAttributes->GetValue(AttributeType::AutoCrit) > 0) {
			return true;
		}

		const auto& attacker = attackerAttributes->GetOwnerObject();
		if (!attacker) {
			return false;
		}

		// A hero's rating goes through the level's rating table, and anything else's counts in
		// whole percents (from the client: RatingConversion is only read for players).
		const float perPercent = attacker->GetPlayerIndex() != 0xFF ? GetRatingPerPercent() : 0.f;
		return utils::random::get<float>(0.f, 1.f) < HitRoll::CriticalChance(attackerAttributes->GetValue(AttributeType::CriticalRating), perPercent);
	}

	void Object::DistributeDamageAmongSquad(float damage) {
		float distribute = GetAttributeValue(AttributeType::DistributeDamageAmongSquad);
		if (distribute <= 0) {
			return;
		}

		//
	}

	int32_t Object::CanUseAbility(
		const AbilityPtr& ability,
		uint32_t abilityIndex,
		int32_t rank,
		const ObjectPtr& target,
		const glm::vec3& targetPosition
	) {
		if (!ability) {
			return -9984;
		}

		if (rank > 7) {
			// Rank cannot be higher than 7?
			return -9994;
		}

		if (IsPlayerControlled()) {
			const auto& player = GetPlayer();
			if (player) {
				// 0x9e0660 gives -0x2704 for an index the player has not unlocked (0x9c2a60).
				if (!player->IsAbilityUnlocked(abilityIndex)) {
					return -9988;
				}

				if (abilityIndex >= 6) {
					const auto& character = player->GetCharacter(abilityIndex - 6);
					if (character.GetHealth() <= 0) {
						return -9990;
					}
				}
			}
		}

		const auto descriptors = utils::enum_wrapper { ability->GetDescriptors() };
		if (descriptors.test(Game::Descriptors::IsBasic)) {
			if (target && target->GetHealth() <= 0) {
				return -9989;
			}
		} else {
			if (GetAttributeValue(AttributeType::Silence) != 0) {
				return -9993;
			}
		}

		// Cooldown
		if (HasCooldown(ability->GetId())) {
			return -10000;
		}

		const auto& self = shared_from_this();
		if (GetMana() < CastPayment(*this, *ability, ability->GetId(), rank).GetCost().mana) {
			return -9997;
		}
		
		if (!ability->IsInRange(self, target, targetPosition, rank)) {
			return ability->ShouldPursue();
		}

		if (ability->IsAbleToHit(self, target, targetPosition, rank)) {
			//
		}

		return 0;
	}

	void Object::RequestAbility(const AbilityPtr& ability, const ObjectPtr& attacker) {
		// auto value = CanUseAbility(ability);
		// if (value != 0) {
		// 	return;
		// }

		// if (ability->RequiresAgent()) {

		// }


	}

	void Object::RequestModifier(const ObjectPtr& attacker) {

	}

	void Object::OnChangeHealth(float healthChange) {
		// TODO: Add scripting event (lua)
		SetHealth(GetHealth() + healthChange);
	}

	void Object::OnChangeMana(float manaChange) {
		// TODO: Add scripting event (lua)
		SetMana(GetMana() + manaChange);
	}

	void Object::OnDeath() {
		//
	}

	void Object::OnResurrect() {
		// Set corpse state to "Not dead"
		if (HasCombatantData()) {
			mCombatantData->mCorpseState = CorpseState::Alive;
		}

		// Its death behavior is left first, so what the healing script does next (RepairResurrected's
		// get-up animation) is not undone by the exit's ResetAnimationState an update later.
		if (mAI) {
			mAI->OnRevived();
		}

		// Passives usually end on death, so it starts again.
		GetGame().StartPassive(shared_from_this());
		// A repaired robot fights again, so it no longer counts as killed (DefeatAllMonsters).
		GetGame().OnObjectRevived(shared_from_this());
	}

	// Interactable data
	bool Object::HasInteractableUsesLeft() const {
		if (mNoun) {
			if (mNoun->GetDoorData() != nullptr ||
				mNoun->GetSwitchData() != nullptr ||
				mNoun->GetPressureSwitchData() != nullptr
			) {
				return true;
			}
		}

		if (HasInteractableData()) {
			return mInteractableData->GetTimesUsed() < mInteractableData->GetUsesAllowed();
		}
		return false;
	}

	// Agent Blackboard
	uint32_t Object::GetTargetId() const {
		return HasAgentBlackboardData() ? mAgentBlackboardData->GetTargetId() : 0;
	}

	void Object::SetTargetId(uint32_t id) {
		if (HasAgentBlackboardData()) {
			mAgentBlackboardData->SetTargetId(id);
		}
	}

	StealthType Object::GetStealthType() const {
		return HasAgentBlackboardData() ? mAgentBlackboardData->GetStealthType() : StealthType::None;
	}

	void Object::SetStealthType(StealthType stealthType) {
		if (HasAgentBlackboardData()) {
			mAgentBlackboardData->SetStealthType(stealthType);
		}
	}

	bool Object::IsInCombat() const {
		return HasAgentBlackboardData() ? mAgentBlackboardData->IsInCombat() : 0;
	}

	void Object::SetInCombat(bool inCombat) {
		if (HasAgentBlackboardData()) {
			mAgentBlackboardData->SetInCombat(inCombat);
		}
	}

	bool Object::IsTargetable() const {
		return HasAgentBlackboardData() ? mAgentBlackboardData->IsTargetable() : 0;
	}

	void Object::SetTargetable(bool targetable) {
		if (HasAgentBlackboardData()) {
			mAgentBlackboardData->SetTargetable(targetable);
		}
	}

	uint32_t Object::GetNumAttackers() const {
		return HasAgentBlackboardData() ? mAgentBlackboardData->GetNumAttackers() : 0;
	}

	void Object::SetNumAttackers(uint32_t attackers) {
		if (HasAgentBlackboardData()) {
			mAgentBlackboardData->SetNumAttackers(attackers);
		}
	}

	// Network & reflection
	void Object::WriteTo(RakNet::BitStream& stream) const {
		// This seems unused.

		using RakNet::bytes_to_bits;
		using RakNet::ReallocateStream;

		constexpr auto size = bytes_to_bits(0x308);
		const auto writeOffset = ReallocateStream(stream, size);

		// Find a nicer solution but... just dont store an extra int because i dont wanna.
		const auto& owner = GetOwnerObject();

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x010));
		Write<float>(stream, mScale);
		Write<float>(stream, mMarkerScale);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x018));
		Write(stream, GetPosition());
		Write(stream, mOrientation);
		Write(stream, mLinearVelocity);
		Write(stream, mAngularVelocity);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x050));
		Write<uint32_t>(stream, owner ? owner->GetId() : 0);
		Write<uint8_t>(stream, mTeam);
		Write<uint8_t>(stream, mPlayerIndex);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x058));
		Write<uint32_t>(stream, mInputSyncStamp);
		Write<bool>(stream, mbPlayerControlled);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x05F));
		Write<bool>(stream, mVisible);
		Write<bool>(stream, mbHasCollision);
		Write<uint8_t>(stream, static_cast<uint8_t>(mMovementType));

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x088));
		Write(stream, mMarkerId);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x0AC));
		Write(stream, mLastAnimationState);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x0B8));
		Write(stream, mLastAnimationPlayTime);
		Write(stream, mOverrideMoveIdleAnimationState);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x258));
		Write(stream, mGraphicsState);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x260));
		Write(stream, mGraphicsStateStartTime);
		Write(stream, mNewGraphicsStateStartTime);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x284));
		Write(stream, mDisableRepulsion);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x288));
		Write(stream, mInteractableState);

		stream.SetWriteOffset(writeOffset + size);
	}

	void Object::WriteReflection(RakNet::BitStream& stream) const {
		RakNet::reflection_serializer<23> reflector(stream);
		reflector.begin();
		if (mDataBits.any()) {
			if (mDataBits.test(0)) { reflector.write<0>(mTeam); }
			if (mDataBits.test(1)) { reflector.write<1>(mbPlayerControlled); }
			if (mDataBits.test(2)) { reflector.write<2>(mInputSyncStamp); }
			if (mDataBits.test(3)) { reflector.write<3>(mPlayerIndex); }
			if (mDataBits.test(4)) { reflector.write<4>(mLinearVelocity); }
			if (mDataBits.test(5)) { reflector.write<5>(mAngularVelocity); }
			if (mDataBits.test(6)) { reflector.write<6>(GetPosition()); }
			if (mDataBits.test(7)) { reflector.write<7>(mOrientation); }
			if (mDataBits.test(8)) { reflector.write<8>(mScale); }
			if (mDataBits.test(9)) { reflector.write<9>(mMarkerScale); }
			if (mDataBits.test(10)) { reflector.write<10>(mLastAnimationState); }
			if (mDataBits.test(11)) { reflector.write<11>(mLastAnimationPlayTime); }
			if (mDataBits.test(12)) { reflector.write<12>(mOverrideMoveIdleAnimationState); }
			if (mDataBits.test(13)) { reflector.write<13>(mGraphicsState); }
			if (mDataBits.test(14)) { reflector.write<14>(mGraphicsStateStartTime); }
			if (mDataBits.test(15)) { reflector.write<15>(mNewGraphicsStateStartTime); }
			if (mDataBits.test(16)) { reflector.write<16>(mVisible); }
			if (mDataBits.test(17)) { reflector.write<17>(mbHasCollision); }

			if (mDataBits.test(18)) {
				const auto& owner = GetOwnerObject();
				reflector.write<18>(owner ? owner->GetId() : 0);
			}

			if (mDataBits.test(19)) { reflector.write<19>(mMovementType); }
			if (mDataBits.test(20)) { reflector.write<20>(mDisableRepulsion); }
			if (mDataBits.test(21)) { reflector.write<21>(mInteractableState); }
			if (mDataBits.test(22)) { reflector.write<22>(mMarkerId); }
		}
		reflector.end();
	}

	void Object::ResetUpdateBits() {
		mDataBits.reset();
	}

	bool Object::NeedUpdate() const {
		return (mFlags & Object::UpdateFlags) || mDataBits.any();
	}

	uint16_t Object::GetFlags() const {
		return mFlags;
	}

	void Object::SetFlags(uint16_t flags) {
		mFlags = static_cast<Flags>(flags);
	}
}
