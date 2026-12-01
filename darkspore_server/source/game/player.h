
#ifndef _GAME_PLAYER_HEADER
#define _GAME_PLAYER_HEADER

// Include
#include "predefined.h"
#include "character.h"
#include "catalyst.h"
#include "noun.h"
#include "overdrive.h"

#include <tuple>
#include <utility>

// Game
namespace Game {
	// PlayerDataBits
	namespace PlayerDataBits {
		enum : uint8_t {
			DataSetup = 0,
			CurrentDeckIndex,
			QueuedDeckIndex,
			CharacterData,
			PlayerIndex,
			Team,
			PlayerOnlineId,
			Status,
			StatusProgress,
			CurrentCreatureId,
			EnergyPoints,
			IsCharged, // overdrive
			DNA,
			CrystalData,
			CrystalBonuses,
			Level,
			Experience,
			ChainProgression,
			LockCamera,
			LockOverdrive,
			LockCrystals,
			LockAbilityMin,
			LockDeckIndexMin,
			DeckScore,
			Count
		};
	}

	// PlayerUpdateBits
	enum PlayerUpdateBits {
		// Characters (creatures)
		CharacterBits = 1 << 0,
		CharacterLeft = CharacterBits << 0,
		CharacterCenter = CharacterBits << 1,
		CharacterRight = CharacterBits << 2,
		CharacterMask = CharacterLeft | CharacterCenter | CharacterRight,

		// Crystals (catalysts)
		CrystalBits = 1 << 3,
		CrystalTopLeft = CrystalBits << 0,
		CrystalTopCenter = CrystalBits << 1,
		CrystalTopRight = CrystalBits << 2,
		CrystalMidLeft = CrystalBits << 3,
		CrystalMidCenter = CrystalBits << 4,
		CrystalMidRight = CrystalBits << 5,
		CrystalBottomLeft = CrystalBits << 6,
		CrystalBottomCenter = CrystalBits << 7,
		CrystalBottomRight = CrystalBits << 8,
		CrystalMask = CrystalTopLeft | CrystalTopCenter | CrystalTopRight |
			CrystalMidLeft | CrystalMidCenter | CrystalMidRight |
			CrystalBottomLeft | CrystalBottomCenter | CrystalBottomRight,

		// Player data
		PlayerBits = 1 << 12,

		// Mask
		Mask = CharacterMask | CrystalMask | PlayerBits
	};

	// Player
	class Player {
		public:
			Player(Instance& instance, const SporeNet::UserPtr& user, uint8_t playerIndex);

			const SporeNet::UserPtr& GetUser() const;

			uint64_t GetOnlineId() const;
			uint8_t GetId() const;

			uint32_t GetCurrentDeckIndex() const;
			std::shared_ptr<PlayerClass> GetCreatureClass(uint8_t creatureIndex) const;
			uint32_t GetAbilityId(uint8_t creatureIndex, uint8_t abilityIndex) const;
			std::tuple<float, float> GetWeaponDamage(uint8_t creatureIndex) const;
			uint32_t GetAbilityRank(uint8_t creatureIndex, uint8_t abilityIndex) const;
			// Whether the client lets this ability index be used (0x9c2a60), from the unlocked count.
			bool IsAbilityUnlocked(uint32_t abilityIndex) const;
			// How many abilities are unlocked (LabsPlayer field 21, client player + 0x1370).
			int32_t GetUnlockedAbilityCount() const;
			// nPlayer.UnlockSecondCreature (0xa050c0): one more squad place, while the count is 1 or less. The
			// server starts every player with all places (0xFF), so outside a test this changes nothing.
			uint32_t GetLockedDeckIndexMin() const { return mLockedDeckIndexMin; }
			void SetLockedDeckIndexMin(uint32_t count);
			void UnlockSecondCreature();
			// The count the level starts with (AbilityUnlocks::StartCount), sent in the next update.
			void ResetAbilityUnlocks();
			// nPlayer.UnlockNextAbility (0xa05120): one more unlocked, sent in the next update. Gives
			// the count before and after.
			std::pair<int32_t, int32_t> UnlockNextAbility();
			// Whether the next update carries a new unlocked count. It is sent once per change, so the
			// update that carries it goes reliably (Server::SendLabsPlayerUpdate).
			bool HasUnlockedCountUpdate() const;
			// nPlayer.HasBeatenThisLevel (0xa054c0): this player's chain progression against a level.
			bool HasBeatenLevel(uint32_t levelIndex) const;
			// The account's chain progression (LabsPlayer field 17); set by hand only by the self-check.
			void SetChainProgression(uint32_t progression);
			// The level is over and its world goes (a chain move): the hero objects are dropped (they die with
			// their ObjectManager) and the status is 0. The catalysts stay: they persist through a chain
			// (tip 0x0b4c36f9). The new heroes come from the squad the Continue names (SetSquad).
			void EndLevel();
			uint32_t GetChainProgression() const { return mChainProgression; }
			// Catalysts. The lock is LabsPlayer field 20, mbLockedCrystals (client player +0x136d), which
			// nPlayer.UnlockCrystals clears (0xa051e0, the 1-3 tutorial job). INFERRED: an account that has
			// not beaten 1-3 starts locked (CATALYST_GATE; ABILITY_UNLOCKS false opens it for everyone).
			void ResetCrystalLock();
			void UnlockCrystals();
			bool AreCrystalsUnlocked() const { return !mbLockedCrystals; }
			// How many of the nine slots this account has (its unlock_catalysts, 1 to 9): a pickup fills
			// the first free one of those.
			uint32_t GetCatalystSlotCount() const { return mCatalystSlots; }

			// Overdrive (game/overdrive.h, OVERDRIVE). The meter, the running flag and the lock go to the
			// client as LabsPlayer fields 10, 11 and 19 whenever they change.
			// The level's start: 20 on the meter, locked until 2-1 is beaten.
			void ResetOverdrive();
			// nPlayer.UnlockOverdrive (the 2-1 tutorial job, 0xa051be): unlocked, with a full meter.
			void UnlockOverdrive();
			bool IsOverdriveUnlocked() const { return !mOverdrive.locked; }
			bool CanUseOverdrive() const;
			bool AddOverdriveKill(float buildup);
			bool StartOverdrive();
			// True when it has just run out.
			bool TickOverdrive(float seconds, float duration);
			bool EndOverdrive();
			const OverdriveMeter& GetOverdrive() const { return mOverdrive; }

			// Overdrive is running (mbIsCharged, IsOverdriveActive 0x9c2a20).
			bool IsOverdriveCharged() const;

			void Setup();

			void GetStatus(uint32_t& status, float& progress) const;
			void SetStatus(uint32_t status, float progress);
			// Sent to the client, which then keeps its camera still (nPlayer.LockCamera).
			void SetCameraLocked(bool locked);

			ObjectPtr GetCharacterObject(uint32_t index) const;
			ObjectPtr GetDeployedCharacterObject() const;

			bool SwapCharacter(uint32_t index);
			bool SyncCharacterData();

			SporeNet::SquadPtr GetSquad() const;
			void SetSquad(const SporeNet::SquadPtr& squad);

			const Character& GetCharacter(uint32_t index) const;
			// Its hero object is made here. Also for the self-check, whose user has no creatures.
			void SetCharacter(Character&& character, uint32_t index);

			uint32_t GetOpenCatalystSlot() const;
			Catalyst GetCatalyst(uint32_t index) const;
			void SetCatalyst(const Catalyst& crystal, uint32_t index);

			uint16_t GetUpdateBits() const;
			void SetUpdateBits(uint16_t bits);
			void ResetUpdateBits();

			void WriteTo(RakNet::BitStream& stream) const;
			void WriteReflection(RakNet::BitStream& stream) const;

		private:
			bool NeedUpdate() const;

			void UpdateCatalystBonuses();

		private:
			Instance& mInstance;

			SporeNet::UserPtr mUser;
			SporeNet::SquadPtr mSquad;

			std::array<ObjectPtr, 3> mCharacterObjects;
			std::array<Character, 3> mCharacterData;
			std::array<Catalyst, 9> mCatalysts {};
			std::array<bool, 8> mCatalystBonuses { false };

			uint64_t mPlayerOnlineId = 0;

			uint32_t mStatus = 0;
			uint32_t mCurrentCreatureId = 0;
			uint32_t mAvatarLevel = 0;
			uint32_t mChainProgression = 0;
			uint32_t mCatalystSlots = 9;
			OverdriveMeter mOverdrive;
			void SyncOverdrive();
			// LabsPlayer field 21, client player + 0x1370: how many abilities are unlocked. The name is
			// the client's own (its reflection's "mLockedAbilityMin"); it is compared signed.
			int32_t mLockedAbilityMin = 0;
			uint32_t mLockedDeckIndexMin = 0;
			uint32_t mDeckScore = 0;

			int32_t mCurrentDeckIndex = 0;
			int32_t mQueuedDeckIndex = 0;
			int32_t mDNA = 0;

			float mStatusProgress = 0.f;
			float mEnergyPoints = 0.f;
			float mAvatarXP = 0.f;

			uint8_t mPlayerIndex = 0;
			uint8_t mTeam = 0;

			bool mbDataSetup = false; // if true then game thinks your lvl/xp is capped (demo mode?)
			bool mbIsCharged = false;
			bool mLockCamera = false;
			bool mbLockedOverdrive = false;
			bool mbLockedCrystals = false;

			std::bitset<PlayerDataBits::Count> mDataBits;
			uint16_t mUpdateBits = 0;

			friend class Instance;
	};

	using PlayerPtr = std::shared_ptr<Player>;
}

#endif
