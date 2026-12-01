
#ifndef _GAME_OBJECT_HEADER
#define _GAME_OBJECT_HEADER

// Include
#include "aggrolist.h"
#include "aibrain.h"
#include "pursuit.h"
#include "effectlist.h"
#include "noun.h"
#include "attributes.h"
#include "attributestack.h"
#include "behaviorrunner.h"
#include "cooldowntable.h"
#include "hitroll.h"
#include "locomotion.h"
#include "lua.h"
#include "serverevent.h"

#include <map>
#include <string_view>
#include <tuple>

// Predefined
namespace SporeNet { class Part; }

// Game
namespace Game {

	// DamageResult
	// One hit: whether it landed (see HitRoll for dodge, resist and immune), and how hard.
	struct DamageResult {
		bool landed = false;
		float damage = 0;
		bool critical = false;
		HitOutcome outcome = HitOutcome::Hit;
	};

	// The client's combat flags for a hit: Dodge, Resist or Immune, or for one that landed as the native
	// event builder sets them (0x9e4d90): Damage when it did any, KillingBlow when it left the target
	// at 0 health, and Critical. The client's kill handling (0x4e2cc6, a teammate's hero died) needs
	// KillingBlow.
	CombatEventFlags CombatFlagsFor(const DamageResult& result, bool killed);

	class Object;

	// A hit's damage range with the attacker's side applied (see AttackerDamage and docs/damage.md).
	// The bonuses come from the snapshot, else from the attacker now. The primary stat needs the
	// attacker's class, so without the attacker it is left out. An enemy's hit then grows with the
	// game's level (NpcScaling::DamageMultiplier, ENEMY_SCALING).
	std::tuple<float, float> ScaleForAttacker(const Instance& game,
		const Object* attacker, const AttributesPtr& snapshot, const std::tuple<float, float>& range,
		DamageType type, DamageSource source, float coefficient, Descriptors descriptors);
	class ObjectManager;

	using ObjectPtr = std::shared_ptr<Object>;

	// StealthType
	enum class StealthType : uint8_t {
		None = 0,
		Technology,
		Supernatural,
		FullyInvisible
	};

	// CorpseState
	enum class CorpseState : uint32_t {
		Alive = 0,
		Unknown,
		Vaporized
	};

	// CombatantData
	class CombatantData {
		public:
			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

		private:
			CorpseState mCorpseState = CorpseState::Alive;

			float mHitPoints = 0;
			float mManaPoints = 0;

			bool mCorpseFadingAway = false;

			friend class Object;
	};

	// InteractableData
	class InteractableData {
		public:
			InteractableData(const ObjectPtr& object);

			uint32_t GetAbility() const;
			void SetAbility(uint32_t ability);

			int32_t GetTimesUsed() const;
			void SetTimesUsed(int32_t timesUsed);

			int32_t GetUsesAllowed() const;
			void SetUsesAllowed(int32_t usesAllowed);

			// Server only, never sent: what its drop is worth (0x9ce140 reads the interactable's +0x10 for an
			// object without an NPC class). The marker's challengeValue, else the noun's.
			int32_t GetChallengeValue() const { return mChallengeValue; }
			void SetChallengeValue(int32_t challengeValue) { mChallengeValue = challengeValue; }

			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

		private:
			ObjectPtr mObject;

			uint32_t mAbility = 0;

			int32_t mTimesUsed = 0;
			int32_t mUsesAllowed = 0;
			int32_t mChallengeValue = 0;

			friend class Object;
	};

	// LootData
	class LootData {
		public:
			LootData(const ObjectPtr& object);

			uint32_t GetRigblockAsset() const;
			uint32_t GetPrefixAsset() const;
			uint32_t GetPrefixSecondaryAsset() const;
			uint32_t GetSuffixAsset() const;

			int32_t GetLevel() const;
			int32_t GetRarity() const;
			int32_t GetCatalystLevel() const;
			int32_t GetCatalystType() const;

			bool IsCatalystPrismatic() const;

			void SetId(uint64_t id);
			void SetInstanceId(uint64_t id);

			void SetPart(const SporeNet::Part& part);
			// An in-level item (LOOT_DROPS): asset hashes, level and the client rarity as they go out.
			void SetItem(uint32_t rigblock, uint32_t suffix, uint32_t prefix, uint32_t prefixSecondary, int32_t level, int32_t clientRarity);
			float GetDNAAmount() const { return mDNAAmount; }
			void SetDNAAmount(float amount);
			void SetCatalyst(const Catalyst& catalyst);

			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

		private:
			ObjectPtr mObject;

			uint64_t mId = 0;
			uint64_t mInstanceId = 0;

			uint32_t mRigblockAsset = 0;
			uint32_t mSuffixAssetId = 0;
			uint32_t mPrefixAssetId = 0;
			uint32_t mSecondaryPrefixAssetId = 0;

			int32_t mItemLevel = 0;
			int32_t mRarity = 0;
			int32_t mCatalystLevel = 0;
			int32_t mCatalystType = 0;

			float mDNAAmount = 0;

			bool mCatalystPrismatic = false;

			friend class Object;
	};

	// AgentBlackboard
	class AgentBlackboard {
		public:
			AgentBlackboard(const ObjectPtr& object);

			uint32_t GetTargetId() const;
			void SetTargetId(uint32_t id);

			uint32_t GetNumAttackers() const;
			void SetNumAttackers(uint32_t attackers);

			StealthType GetStealthType() const;
			void SetStealthType(StealthType stealthType);

			bool IsInCombat() const;
			void SetInCombat(bool inCombat);

			bool IsTargetable() const;
			void SetTargetable(bool targetable);

			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

		private:
			ObjectPtr mObject;

			uint32_t mTargetId = 0;
			uint32_t mNumAttackers = 0;

			StealthType mStealthType = StealthType::None;

			bool mInCombat = false;
			bool mTargetable = false;
	};

	// Modifier
	class Modifier {
		public:
			Modifier(const ObjectPtr& object, uint32_t id);

			uint32_t GetDuration() const;
			void SetDuration(uint32_t duration);
			void ResetDuration();

			uint8_t GetStackCount() const;
			void SetStackCount(uint8_t count);

		private:
			ObjectPtr mObject;
			ObjectPtr mTargetObject;

			uint64_t mTimestamp = 0;

			uint32_t mId = 0;
			uint32_t mDuration = 0xFFFFFFFF;

			uint8_t mStackCount = 0;

			bool mBind = false;
			bool mDirty = true;
	};

	struct GambitCast;

	// AI
	// Runs an NPC's AI definition. Hero summons run their gambits (GambitRunner) at the nearest
	// hostile. Other NPCs only run theirs with AI_MOBS on (RunsGambits), and then think as the
	// client's creature tree does (aibrain.h), fighting from a threat list (AggroList); with it off
	// they keep what they did before. See docs/ai.md.
	// Belongs to its object, so it holds it by reference (a shared pointer to its owner kept every
	// NPC alive), and its target weakly, so a target that is gone is dropped.
	class AI {
		public:
			explicit AI(Object& object);

			// For the checks: how many times a mob's brain has run its gambits (process-wide), so a check
			// with AI_MOBS on can prove brains ran.
			static uint64_t BrainTicksForCheck();

			void OnTick();

			// Before the object goes: its behavior's exit step still finds it.
			void OnRemoved();

			// Brought back (Object::OnResurrect): nBehavior_Death is left now, before the script that healed
			// it goes on. The client's brain leaves its death leaf (whose exit resets the animation) before
			// it serves the RepairResurrected that the repair queued (0x9e1540 -> 0xa20c30), so the get-up
			// animation comes last. INFERRED: the order is drawn from the queueing and the tree, not stepped.
			void OnRevived();

			// Whether its death runs nBehavior_Death (Die), which sends the death animation and removes the
			// body itself.
			bool RunsDeathBehavior() const;
			// Whether its death and revive go through the brain (Die, OnRevived): UsesBrain, or a self-check's
			// SetDeathBehaviorForCheck.
			bool RunsBrainDeath() const;

			// Self-checks only: runs the brain's death and revive (Die, OnRevived) with AI_MOBS off, so the
			// game's nBehavior_Death can be checked. Only those read the flag (RunsBrainDeath); UsesBrain,
			// and with it the living think, aggro and threat, are not changed.
			void SetDeathBehaviorForCheck(bool on) { mDeathBehaviorForCheck = on; }

			// nAgent's aggro list (GetTargetsOnAggroList 0xa07f50). A mob's is its threat list, highest
			// first; a summon's is the live hostile creatures within its aggro range, nearest first
			// (OrderHostiles).
			std::vector<uint32_t> GetAggroList() const;
			// nAgent.GetBestTarget (0xa00d80): a mob's first entry that may be fought (0x9e3e50), a
			// summon's first hostile.
			ObjectPtr GetBestTarget() const;

			// nAgent.InPerceptionCircle (0xa0aea0): whether a point, widened by a radius, touches the
			// circle the agent perceives (0x9e4040): max(aggroRange, alertRange), or 20 without an NPC
			// class. It is centred on the agent, or on its owner for a pet. The client moves a pet's
			// circle ahead of its owner by the camera's yaw; the server has no camera, so it is the
			// owner. Pets leave a fight that strays outside it.
			bool InPerceptionCircle(const glm::vec3& point, float radius) const;

			// Threat, for the scripts' nGameObject functions and the server's own sources.
			// AddAggro (0x9e4640): flags are AggroFlags (AddAggroForObject passes Script). A first
			// aggro alerts the agent's allies.
			void AddAggro(uint32_t sourceId, float amount, uint32_t flags, std::string_view reason);
			// AlertObject (0x9e4870).
			// late: as an ally an agent alerts on its first aggro, which reacts after a delay.
			void AlertObject(uint32_t sourceId, bool late = false);
			// GetAggroForObject (0xa02c20): 0 for a source that is not listed.
			float GetAggro(uint32_t sourceId) const;
			// IgnoreFirstAggro (0x9e3cc0).
			void IgnoreFirstAggro();
			// OverrideFirstAggro (0xa02cf0): the ability its first aggro or alert casts instead.
			void OverrideFirstAggro(uint32_t abilityId);
			// SetAggroDelegate (0xa02ee0): who the threat for this agent's damage goes to (a trap's or
			// a drone's owner). 0 is the agent itself.
			void SetAggroDelegate(uint32_t id);
			uint32_t GetAggroDelegate() const;
			// IsStimulusActive (0xa030f0), with AIStimulus masks.
			bool IsStimulusActive(uint32_t mask) const;
			// Whether this agent fights the source now, for the source's mNumAttackers.
			bool IsAttacking(uint32_t sourceId) const;

			// The agent's object lost health to the attacker (its snapshot's owner).
			// Approximate, server-only: threat equal to the damage (see docs/ai.md).
			void OnDamaged(const Object& attacker, float damage);

		private:
			// Whether the mob brain runs this agent: AI_MOBS is on and it is not a hero's summon.
			bool UsesBrain() const;

			// Picks and casts a gambit, a few times a second rather than on every update: a
			// condition is a script, and a cast that fails before it pays its cooldown would
			// otherwise go again on the next update.
			void Think();
			const Phase* CurrentPhase(const AIDefinition& definition) const;
			// A turret has no locomotion to turn it, so it turns itself to its target.
			void TurnToward(const ObjectPtr& target);

			// The idle behavior (follow the owner) while no ability of the agent runs: combatIdle in
			// combat, passiveIdle out of it (0xa21c10, 0xa214d0).
			void RunIdle(const AIDefinition& definition);
			// Walks up to the cast's target until it is in reach (Pursuit): a mob straight at it (slot 0),
			// a hero's summon to its slot around it (slots -1.5 to 1.5, about two footprints apart).
			void Pursue(const GambitCast& cast, float range, float slot);

			// What every NPC did before gambits ran: the first-aggro cast at the first player in
			// aggro range, and turning to face them.
			void TickWithoutGambits();
			ObjectPtr FindPlayerInAggroRange() const;

			bool Cast(uint32_t abilityId, const ObjectPtr& target, const glm::vec3& position);
			bool Cast(const AbilityPtr& ability, const ObjectPtr& target, const glm::vec3& position);

			// The mob brain (aibrain.h): one think of the creature tree.
			void Brain();
			// Brain init (0xa22a50), at creation: the secondary-start roll, and hiding an agent that
			// starts invisible before the clients first hear of it.
			void InitBrain();
			void Die();
			// Entries whose object is gone, dead or out of the world are dropped.
			void ForgetLostTargets();
			// Its aggro trigger: a hero or summon that comes within aggroRange is listed.
			void Perceive();
			void AlertAllies(uint32_t sourceId);
			void React(AggroStimulus stimulus);
			// The blackboard the clients mirror (AgentBlackboardUpdate 0x99): target and inCombat.
			void UpdateCombatState(const ObjectPtr& target, bool inCombat);
			// The source's mNumAttackers: how many live agents fight it.
			void RefreshAttackers(uint32_t sourceId) const;
			// One of its abilities that needs the agent still runs (0x9dee30).
			bool HasRunningAgentCast() const;
			// Casts a reaction to an aggro stimulus; false when it has none to cast.
			bool CastReaction(uint32_t abilityId, const ObjectPtr& target);
			// Its gambits, or the idle that goes with what it is doing when none can go.
			void Fight(const AIDefinition& definition, const ObjectPtr& target, bool inCombat);
			BrainProfile Profile(const AIDefinition& definition) const;
			// Whether it runs the creature tree, with its idles, rather than the short one.
			bool IsCreatureTree() const;

		private:
			Object& mObject;
			std::weak_ptr<Object> mTarget;
			BehaviorRunner mBehavior;

			// The brain's view of its AI definition, read once.
			BrainProfile mProfile;
			AggroList mAggro;
			AIStimuli mStimuli;
			// The hostiles its aggro trigger holds, listed as they came in.
			std::vector<uint32_t> mInAggroRange;

			uint64_t mNextThink = 0;
			uint64_t mLastThink = 0;

			// The pursuit under way: its target, its slot and when it was last sent.
			Pursuit mPursuit;

			// OverrideFirstAggro's ability, and SetAggroDelegate's object.
			uint32_t mFirstAggroOverride = 0;
			uint32_t mAggroDelegate = 0;

			uint8_t mGambit = 0;

			bool mFirstAggro = false;
			// Its object died and the AI let go of its behavior; it stays still until resurrected.
			bool mDead = false;
			bool mDeathBehaviorForCheck = false;
			// Brain init rolled the secondary start (blackboard +0x588).
			bool mSecondaryStart = false;
			// Hidden at creation for its invisible pre-aggro idle, which has not started yet.
			bool mHiddenAtSpawn = false;
	};

	// ObjectDataBits
	namespace ObjectDataBits {
		enum : uint8_t {
			Team = 0,
			PlayerControlled,
			InputSyncStamp,
			PlayerIndex,
			LinearVelocity,
			AngularVelocity,
			Position,
			Orientation,
			Scale,
			MarkerScale,
			LastAnimationState,
			LastAnimationPlayTime,
			OverrideMoveIdleAnimationState,
			GraphicsState,
			GraphicsStateStartTime,
			NewGraphicsStateStartTime,
			Visible,
			HasCollision,
			OwnerId,
			MovementType,
			DisableRepulsion,
			InteractableState,
			MarkerId,
			Count
		};
	}

	// Object
	class Object : public std::enable_shared_from_this<Object> {
		public:
			enum Flags : uint16_t {
				None							= 0,
				MarkedForDeletion				= 1 << 0,
				Created							= 1 << 1,
				Dirty							= 1 << 2,
				UpdateCombatant					= 1 << 3,
				UpdateAttributes				= 1 << 4,
				UpdateLootData					= 1 << 5,
				UpdateAgentBlackboardData		= 1 << 6,
				UpdateInteractableData			= 1 << 7,
				UpdateLocomotion				= 1 << 8,
				// Never sent to a client: an agent whose noun has no network component (LevelExitPoint).
				ServerOnly						= 1 << 9,

				UpdateFlags = UpdateCombatant | UpdateAttributes | UpdateLootData | UpdateAgentBlackboardData | UpdateInteractableData | UpdateLocomotion
			};

		protected:
			Object(ObjectManager& manager, uint32_t id, uint32_t noun);

		public:
			virtual ~Object() = default;

			virtual void Initialize();

			virtual bool IsTrigger() const { return false; }
			bool IsCreature() const;

			virtual void OnActivate();
			virtual void OnDeactivate();
			virtual void OnTick(float deltaTime);

			void SetTickOverride(sol::protected_function func);
			void SetPassiveAbility(const AbilityPtr& ability);

			ObjectManager& GetObjectManager();
			const ObjectManager& GetObjectManager() const;

			Instance& GetGame();
			const Instance& GetGame() const;

			LuaThread* GetLuaThread() const;
			void SetLuaThread(LuaThread* thread);
			
			bool HasCombatantData() const;
			const std::unique_ptr<CombatantData>& CreateCombatantData();
			const std::unique_ptr<CombatantData>& GetCombatantData() const;

			bool HasInteractableData() const;
			const std::unique_ptr<InteractableData>& CreateInteractableData();
			const std::unique_ptr<InteractableData>& GetInteractableData() const;

			bool HasAttributeData() const;
			const std::unique_ptr<Attributes>& GetAttributeData() const;

			// What a projectile fights with, taken from its caster at launch.
			const AttributesPtr& GetAttributeSnapshot() const;
			void SetAttributeSnapshot(const AttributesPtr& snapshot);

			bool HasLootData() const;
			const std::unique_ptr<LootData>& CreateLootData();
			const std::unique_ptr<LootData>& GetLootData() const;

			bool HasLocomotionData() const;
			const std::unique_ptr<Locomotion>& CreateLocomotionData();
			const std::unique_ptr<Locomotion>& GetLocomotionData() const;

			bool HasAgentBlackboardData() const;
			const std::unique_ptr<AgentBlackboard>& CreateAgentBlackboardData();
			const std::unique_ptr<AgentBlackboard>& GetAgentBlackboardData() const;

			// The NPC's AI, or null for a player's creature.
			const AI* GetAI() const;
			AI* GetAI();

			// Called just before the object is removed, while scripts can still reach it.
			void OnRemoved();

			uint64_t GetAssetId() const;
			// As nGameObject.GetAssetID gives it (0xa08070): the id in decimal.
			std::string GetAssetIdText() const { return std::to_string(GetAssetId()); }
			// nGameObject.SetGravityForce(id, radius, force, forceForMover) (0xa03670) writes the three numbers of
			// the object's gravity component (object +0x2ec, the client's cGravityForce: +8 radius, +0xc force,
			// +0x10 forceForMover, named in its reflection table at 0xf9b950). Only an object whose noun has
			// gravityData has the component (0xa233d2: the Zelem gravity orb, the Scaldron sinkhole); for any
			// other the call does nothing. The client stores the numbers and moves nothing with them: the pull
			// was the original server's (Instance::UpdateGravityPulls, GRAVITY_PULL).
			struct GravityForce {
				float radius = 0;
				float force = 0;
				float forceForMover = 0;
			};
			const GravityForce& GetGravityForce() const { return mGravityForce; }
			bool SetGravityForce(float radius, float force, float forceForMover);
			// nGameObject.TriggerFalseCollision (0xa03700): a projectile is told it hit something that is no
			// object, where it is now (its +0x298 part: collided on, the point its position, the object none).
			// Its flight then ends as a hit on the ground. Nothing for an object that is no projectile.
			bool TriggerFalseCollision();
			// nPhysics.ForceClientUpdate (0xa00360): position, orientation and velocity are sent again.
			void ForceClientUpdate();
			// nGameObject.SetOverlayAnimationState (0xa01810): the state is sent as an overlay.
			void SetOverlayAnimationState(uint32_t state);
			// nGameObject.IsVaporized (0xa02ac0): the combatant data's corpse state is 2.
			bool IsVaporized() const;
			// nGameObject.SetOverrideMoveAnimationState and Reset (0xa01f00, 0xa02210) write the object's +0xc0,
			// which goes to clients as field 12.
			uint32_t GetOverrideMoveAnimationState() const { return mOverrideMoveIdleAnimationState; }
			void SetOverrideMoveAnimationState(uint32_t state);
			void SetAssetId(uint64_t assetId);

			const NounPtr& GetNoun() const;

			uint32_t GetId() const;
			uint32_t GetNounId() const;

			NounType GetType() const;
			NpcType GetNpcType() const;

			const glm::vec3& GetPosition() const;
			void SetPosition(const glm::vec3& position);
			void SetPositionSimulated(const glm::vec3& position);

			const glm::quat& GetOrientation() const;
			void SetOrientation(const glm::quat& orientation);
			// Turned where the clients turn it themselves (a walker faces its way): no ObjectUpdate.
			void SetOrientationSimulated(const glm::quat& orientation);

			const glm::vec3& GetLinearVelocity() const;
			void SetLinearVelocity(const glm::vec3& velocity);

			const glm::vec3& GetAngularVelocity() const;
			void SetAngularVelocity(const glm::vec3& velocity);

			const BoundingBox& GetBoundingBox() const;

			const glm::vec3& GetExtent() const;
			void SetExtent(const glm::vec3& extent);

			float GetFootprintRadius() const;
			// The footprint radius of a creature of this noun at scale 1, before one is made (the
			// director's spawn picks its navmesh layer with it).
			static float GetNounFootprintRadius(const Noun& noun);

			// Its element from its class, numbered as the scripts' nDamageTypes. 0 without a class.
			uint32_t GetCreatureType() const;
			// The radius of a round body that fits the noun's size: half its width, where the
			// footprint reaches the corner of that square.
			float GetBodyRadius() const;
			glm::vec3 GetCenterPoint() const;

			float GetCurrentSpeed() const;
			float GetModifiedMovementSpeed() const;
			// The speed it walks at now, as the client's mover has it (0x9e6640 from 0x9e49d0): the
			// modified movement speed, never below 0.
			float GetWalkSpeed() const;
			// It has a speed to walk at, in or out of combat. Without one the client never walks it.
			bool HasWalkSpeed() const;
			// An NPC whose walks the server follows and streams to the clients as the retail server did
			// (Instance::MoveObject, docs/sync.md): not a hero (IsHero), not a projectile, moved by pathfinding.
			bool IsNpcWalker() const;
			
			// Physics
			std::vector<ObjectPtr> GetCollidingObjectsWith(const CollisionVolume& collisionVolume, const std::vector<NounType>& types) const;
			bool IsColliding() const;
			bool IsProjectile() const;

			// Effects
			// `evicted`: the index of an old copy dropped to make room (EffectList::Add), else 0;
			// `evictedEffect`: that copy's effect.
			uint8_t AddEffect(uint32_t effect, uint8_t* evicted = nullptr, uint32_t* evictedEffect = nullptr);
			uint8_t RemoveEffect(uint32_t effect); // the removed copy's index, 0 when there was none
			bool RemoveEffectByIndex(uint8_t index);

			// Cooldown
			bool HasCooldown(uint32_t abilityId) const;
			CooldownTable& GetCooldowns() { return mCooldowns; }

			// The attribute the ability scales with, as nAbility.GetAbilityAttributeValue gives it.
			float GetAbilityAttributeValue(const Ability& ability) const;

			// Properties
			float GetAttributeValue(uint8_t idx) const;
			float GetAttributeValue(AttributeType type) const;
			// The value before buffs and other changes (AttributeStack's base).
			float GetUnbuffedAttributeValue(AttributeType type) const;
			// nGameObject.MirrorBaseAttributes: a summon's stats as shares of its source's (AttributeMirror).
			void MirrorBaseAttributes(const ObjectPtr& source);
			void SetAttributeValue(uint8_t idx, float value);
			void SetAttributeValue(AttributeType type, float value);

			// A stat that grows with a primary stat (see StatShares) keeps its class base here,
			// and is worked out again whenever that primary stat changes.
			void SetStatShareBase(AttributeType derived, float classBase);

			// A change made by a script. The handle takes it off again.
			uint32_t AddAttributeChange(uint8_t idx, float value, AttributeOp op);
			void RemoveAttributeChange(uint32_t handle);

			PrimaryAttribute GetPrimaryAttribute() const;
			float GetPrimaryAttributeValue() const;

			float GetHealth() const;
			float GetMaxHealth() const;
			void SetHealth(float newHealth);

			// Dies the way a killing hit makes it die. Does nothing to the dead or to non-combatants.
			void Kill();

			float GetMana() const;
			float GetMaxMana() const;
			void SetMana(float newMana);

			ObjectPtr GetOwnerObject() const;
			void SetOwnerObject(const ObjectPtr& object);

			// The modifier whose script made this creature (Char's fire elemental), 0 for any other.
			uint32_t GetSpawnModifier() const;
			void SetSpawnModifier(uint32_t modifierId);

			// When the script that set the current animation started (ms), so an older one's reset
			// leaves it alone.
			uint64_t GetAnimationScriptStart() const;
			// The last whole-body animation state sent (Instance::SendAnimationState, not an overlay's).
			uint32_t GetLastAnimationState() const { return mLastAnimationState; }
			uint64_t GetLastAnimationPlayTime() const { return mLastAnimationPlayTime; }
			void SetAnimationScriptStart(uint64_t startedMs);

			uint32_t GetInputSyncStamp() const;
			void SetInputSyncStamp(uint32_t inputSyncStamp);

			uint32_t GetInteractableState() const;
			void SetInteractableState(uint32_t interactableState);

			uint32_t GetMarkerId() const;
			void SetMarkerId(uint32_t markerId);

			float GetScale() const;
			void SetScale(float scale);

			uint8_t GetTeam() const;
			void SetTeam(uint8_t team);

			MovementType GetMovementType() const;
			void SetMovementType(MovementType movementType);

			PlayerPtr GetPlayer() const;
			uint8_t GetPlayerIndex() const;
			void SetPlayerIndex(uint8_t playerIndex);

			// The player its snapshot counts for: its own index, or a pet's owner's (NpcScaling::SourcePlayerIndex).
			uint8_t GetSourcePlayerIndex() const;

			bool IsPlayerControlled() const;
			bool IsImmobilized() const;

			bool HasCollision() const;
			void SetHasCollision(bool collision);
			// Whether a shot can hit its body: nPhysics.SetObjectAsCollidable (the client's physics body,
			// 0xa24400), which Behavior_Death turns off at a death and ability_burrow under ground. Not
			// the networked mbHasCollision above. A dead creature's is off whatever a script asked.
			bool IsBodyCollidable() const;
			void SetBodyCollidable(bool collidable) { mBodyCollidable = collidable; }
			// The last graphics state sent (Instance::SendObjectGfxState).
			uint32_t GetGraphicsState() const { return mGraphicsState; }

			bool IsVisible() const;
			void SetVisible(bool visible);

			// A squad hero that is not deployed: hidden, and out of the world for searches.
			bool IsInSquadReserve() const { return mInSquadReserve; }
			void SetInSquadReserve(bool reserve) { mInSquadReserve = reserve; }

			// nGameObject.MarkCantDropLoot (0xa03f40) clears the object's can-drop byte (+0x99, set to 1
			// when the object is made, 0x9d1df0); the drop (0x9ce8d0, nGameObject.DropStuffForObject's
			// path into 0x9ce140) does nothing for an object without it. Resurrect scripts and clones
			// (modifier_resurrect, doppler and shadow-boss duplicates) mark theirs.
			bool CanDropLoot() const { return mCanDropLoot; }
			void MarkCantDropLoot() { mCanDropLoot = false; }

			// nGameObject.MarkNotWorthXP (0xa03f70) clears the byte after it (+0x9a, set to 1 with +0x99 when
			// the object is made, 0x9d1fd6). Nothing in the client reads it: what it stopped was the original
			// server's. The Shadow boss's duplicates are marked. INFERRED: that a kill of a marked object
			// gave no XP there. Here XP is given per finished level (xpaward.h), so the flag is kept and
			// nothing reads it yet.
			bool IsWorthXP() const { return mWorthXP; }
			void MarkNotWorthXP() { mWorthXP = false; }

			// Scenery the level places for its clients to show (LEVEL_DESTRUCTIBLES, docs/level-objects.md): a
			// destructible machine the client leaves to the server. It does not think (its AI goes), runs no
			// passive, takes no damage or healing from a script, and no area query finds it (ObjectManager), so
			// neither the AI nor an area attack can pick it; it can still be named by id, as a hero's click
			// names it. A breakable one (IsBreakable) can be hit.
			bool IsLevelScenery() const { return mLevelScenery; }
			void MarkLevelScenery();
			// A piece of level scenery that can be hit and broken (LEVEL_BREAKABLES): it has health, a hero can
			// target it, shots and untyped script area queries find it. Still no AI and no passive, and the
			// server's own area queries (perception, trigger volumes, death witnesses) still leave it out.
			bool IsBreakable() const { return mLevelScenery && mBreakable; }
			// Gives a piece of scenery its combatant data at full health. False when its class gives it none.
			bool MakeBreakable();

			bool IsDirty() const;
			void SetDirty(bool dirty);

			bool IsMarkedForDeletion() const;
			// The clients have been sent its ObjectCreate.
			bool IsCreated() const { return mFlags & Flags::Created; }
			// Kept off every client (Flags::ServerOnly).
			bool IsServerOnly() const { return mFlags & Flags::ServerOnly; }
			void MarkServerOnly() { SetFlags(GetFlags() | Flags::ServerOnly); }
			void MarkForDeletion();

			// Combatant functions
			bool IsOverdriveCharged() const;

			DamageResult TakeDamage(
				const AttributesPtr& attackerAttributes,
				const std::tuple<float, float>& damageRange,
				DamageType damageType, DamageSource damageSource, float damageCoefficient,
				Descriptors descriptors, float damageMultiplier, const glm::vec3& direction
			);

			std::tuple<float, bool> Heal(
				const AttributesPtr& attackerAttributes,
				const std::tuple<float, float>& healRange,
				float healCoefficient,
				Descriptors descriptors,
				bool allowMultipliers,
				bool ignoreCritical
			);

			bool CheckCritical(const AttributesPtr& attackerAttributes) const;
			// Rating per percent of dodge, resist and critical chance at this level.
			float GetRatingPerPercent() const;
			void DistributeDamageAmongSquad(float damage);

			int32_t CanUseAbility(
				const AbilityPtr& ability,
				uint32_t abilityIndex,
				int32_t rank,
				const ObjectPtr& target,
				const glm::vec3& targetPosition
			);
			
			void RequestAbility(const AbilityPtr& ability, const ObjectPtr& attacker);
			void RequestModifier(const ObjectPtr& attacker);

			void OnChangeHealth(float healthChange);
			void OnChangeMana(float manaChange);

			void OnDeath();
			void OnResurrect();

			// Interactable data
			bool HasInteractableUsesLeft() const;

			// Agent Blackboard
			uint32_t GetTargetId() const;
			void SetTargetId(uint32_t id);

			StealthType GetStealthType() const;
			void SetStealthType(StealthType stealthType);

			bool IsInCombat() const;
			void SetInCombat(bool inCombat);

			bool IsTargetable() const;
			void SetTargetable(bool targetable);

			// How many NPCs fight it (mNumAttackers): the client reads a hero's for its music (0x4e64d0).
			uint32_t GetNumAttackers() const;
			void SetNumAttackers(uint32_t attackers);

			// Network & reflection
			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

			void ResetUpdateBits();

		protected:
			bool NeedUpdate() const;

			uint16_t GetFlags() const;
			void SetFlags(uint16_t flags);

			void RefreshStatShares(AttributeType primary);

		protected:
			ObjectManager& mManager;

			// TODO: add some better way for handling the abilities
			LuaThread* mLuaThread { nullptr };

			sol::protected_function mTickOverride = sol::nil;
			AbilityPtr mPassiveAbility;

			BoundingBox mBoundingBox;

			std::unordered_map<uint32_t, std::shared_ptr<Modifier>> mModifiers;
			AttributesPtr mAttributeSnapshot;
			CooldownTable mCooldowns;

			std::unique_ptr<EffectList> mEffects;
			std::unique_ptr<Attributes> mAttributes;
			AttributeStack mAttributeStack;
			std::map<AttributeType, float> mStatShareBases;
			std::unique_ptr<CombatantData> mCombatantData;
			std::unique_ptr<InteractableData> mInteractableData;
			std::unique_ptr<LootData> mLootData;
			std::unique_ptr<Locomotion> mLocomotionData;
			std::unique_ptr<AgentBlackboard> mAgentBlackboardData;
			std::unique_ptr<AI> mAI;

			NounPtr mNoun;

			ObjectPtr::weak_type mOwnerObject;
			uint32_t mSpawnModifier = 0;
			uint64_t mAnimationScriptStart = 0;

			uint64_t mAssetId;

			uint32_t mId;
			uint32_t mNounId;

			MovementType mMovementType = MovementType::Default;

			Flags mFlags = Flags::None;

			// mostly reflection for now
			glm::quat mOrientation {};
			glm::vec3 mLinearVelocity {};
			glm::vec3 mAngularVelocity {};

			uint64_t mLastAnimationPlayTime = 0;
			uint64_t mGraphicsStateStartTime = 0;
			uint64_t mNewGraphicsStateStartTime = 0;

			uint32_t mInputSyncStamp = 0;
			uint32_t mLastAnimationState = 0;
			uint32_t mOverrideMoveIdleAnimationState = 0;
			uint32_t mGraphicsState = 0;
			uint32_t mInteractableState = 0;
			uint32_t mMarkerId = 0;

			float mScale = 1;
			float mMarkerScale = 1;

			uint8_t mTeam = 0;
			uint8_t mPlayerIndex = 0xFF;

			bool mbPlayerControlled = false;
			bool mVisible = true;
			bool mInSquadReserve = false;
			bool mCanDropLoot = true;
			bool mWorthXP = true;
			GravityForce mGravityForce;
			bool mLevelScenery = false;
			bool mBreakable = false;
			bool mbHasCollision = true;
			bool mBodyCollidable = true;
			bool mDisableRepulsion = false;

			std::bitset<ObjectDataBits::Count> mDataBits;

			friend class Instance;
			friend class ObjectManager;
			friend class InteractableData;
			friend class LootData;
			friend class AgentBlackboard;
			friend class Locomotion;
	};
}

#endif
