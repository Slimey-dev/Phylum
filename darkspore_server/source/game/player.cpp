
// Include
#include "player.h"

#include <algorithm>

#include "abilityunlocks.h"
#include "config.h"
#include "instance.h"
#include "objectmanager.h"
#include "xptable.h"

#include "sporenet/user.h"

#include "utils/functions.h"

#include "raknet/types.h"

// Game
namespace Game {
	// Player
	Player::Player(Instance& instance, const SporeNet::UserPtr& user, uint8_t playerIndex) : mInstance(instance), mUser(user) {
		mPlayerIndex = playerIndex;
		mDataBits.set(PlayerDataBits::PlayerIndex);

		// Read under the reward mailbox's mutex: the HTTP thread's commit raises it (SAVE_PROGRESSION).
		mChainProgression = user->get_rewards().View(user->get_account()).chainProgression;
		mDataBits.set(PlayerDataBits::ChainProgression);

		// Some data bits to clear out data from previous missions. Heroes need none: each new
		// character sends all its fields in its own update.
		mDataBits.set(PlayerDataBits::CrystalData);
		mDataBits.set(PlayerDataBits::CrystalBonuses);

		//
		Setup();
	}

	const SporeNet::UserPtr& Player::GetUser() const {
		return mUser;
	}

	uint64_t Player::GetOnlineId() const {
		return mPlayerOnlineId;
	}

	uint8_t Player::GetId() const {
		return mPlayerIndex;
	}

	uint32_t Player::GetCurrentDeckIndex() const {
		return mCurrentDeckIndex;
	}

	std::shared_ptr<PlayerClass> Player::GetCreatureClass(uint8_t creatureIndex) const {
		if (creatureIndex >= 3) {
			creatureIndex = 0;
		}
		if (!mSquad) {
			return nullptr;
		}

		const auto& creatureIds = mSquad->GetCreatureIds();
		const auto& creature = mUser->GetCreatureById(creatureIds[creatureIndex]);
		if (!creature) {
			return nullptr;
		}

		const auto& noun = NounDatabase::Instance().Get(creature->GetNoun());
		if (!noun) {
			return nullptr;
		}
		return noun->GetPlayerClassData();
	}

	uint32_t Player::GetAbilityId(uint8_t creatureIndex, uint8_t abilityIndex) const {
		// creature_templates.json has no ability data, the real ids live in the player classes.
		// specialAbility1 is the basic attack on every hero class.
		switch (abilityIndex) {
			case 0: case 2: case 3: {
				const auto playerClass = GetCreatureClass(creatureIndex);
				if (!playerClass) {
					return 0;
				}

				switch (abilityIndex) {
					case 0: return playerClass->GetAbility(PlayerAbility::Special1);
					case 2: return playerClass->GetAbility(PlayerAbility::Special2);
					case 3: return playerClass->GetAbility(PlayerAbility::Special3);
				}
				break;
			}

			case 6: case 7: case 8: {
				const auto playerClass = GetCreatureClass(abilityIndex - 6);
				if (playerClass) {
					return playerClass->GetAbility(PlayerAbility::Passive);
				}
				break;
			}
		}

		return 0;
	}

	std::tuple<float, float> Player::GetWeaponDamage(uint8_t creatureIndex) const {
		const auto playerClass = GetCreatureClass(creatureIndex);
		if (!playerClass) {
			return { 0.f, 0.f };
		}
		return { playerClass->GetWeaponMinDamage(), playerClass->GetWeaponMaxDamage() };
	}

	uint32_t Player::GetAbilityRank(uint8_t creatureIndex, uint8_t abilityIndex) const {
		if (creatureIndex >= 3) {
			creatureIndex = 0;
		}

		const auto& characterData = mCharacterData[std::clamp<size_t>(creatureIndex, 0, mCharacterData.size() - 1)];
		return characterData.mAbilityRanks[std::clamp<size_t>(abilityIndex, 0, 8)];
	}

	bool Player::IsAbilityUnlocked(uint32_t abilityIndex) const {
		return AbilityUnlocks::IsUnlocked(mLockedAbilityMin, abilityIndex, static_cast<uint32_t>(mCurrentDeckIndex));
	}

	int32_t Player::GetUnlockedAbilityCount() const {
		return mLockedAbilityMin;
	}

	void Player::ResetAbilityUnlocks() {
		mLockedAbilityMin = AbilityUnlocks::StartCount(mInstance.GetChainData().GetLevelIndex(), mChainProgression,
			Config::GetBool(ConfigKey::CONFIG_ABILITY_UNLOCKS), Config::GetBool(ConfigKey::CONFIG_DIRECTOR_ENCOUNTERS));
		mDataBits.set(PlayerDataBits::LockAbilityMin);
		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}

	std::pair<int32_t, int32_t> Player::UnlockNextAbility() {
		// The native changes only the count; the server sends it in the player's next update.
		const int32_t before = mLockedAbilityMin;
		mLockedAbilityMin = AbilityUnlocks::Next(before);
		mDataBits.set(PlayerDataBits::LockAbilityMin);
		SetUpdateBits(PlayerUpdateBits::PlayerBits);
		return { before, mLockedAbilityMin };
	}

	void Player::SetLockedDeckIndexMin(uint32_t count) {
		mLockedDeckIndexMin = count;
		mDataBits.set(PlayerDataBits::LockDeckIndexMin);
		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}

	void Player::UnlockSecondCreature() {
		// Compared signed, as the client does (0xa05107).
		if (static_cast<int32_t>(mLockedDeckIndexMin) <= 1) {
			SetLockedDeckIndexMin(mLockedDeckIndexMin + 1);
		}
	}

	bool Player::HasUnlockedCountUpdate() const {
		return mDataBits.test(PlayerDataBits::LockAbilityMin);
	}

	void Player::EndLevel() {
		for (auto& object : mCharacterObjects) {
			object.reset();
		}
		mStatus = 0;
	}

	bool Player::HasBeatenLevel(uint32_t levelIndex) const {
		return AbilityUnlocks::HasBeaten(mChainProgression, levelIndex);
	}

	void Player::SetChainProgression(uint32_t progression) {
		mChainProgression = progression;
		mDataBits.set(PlayerDataBits::ChainProgression);
		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}

	bool Player::IsOverdriveCharged() const {
		return mbIsCharged;
	}

	void Player::SyncOverdrive() {
		bool changed = false;
		if (mEnergyPoints != mOverdrive.energy) {
			mEnergyPoints = mOverdrive.energy;
			mDataBits.set(PlayerDataBits::EnergyPoints);
			changed = true;
		}
		if (mbIsCharged != mOverdrive.active) {
			mbIsCharged = mOverdrive.active;
			mDataBits.set(PlayerDataBits::IsCharged);
			changed = true;
		}
		if (mbLockedOverdrive != mOverdrive.locked) {
			mbLockedOverdrive = mOverdrive.locked;
			mDataBits.set(PlayerDataBits::LockOverdrive);
			changed = true;
		}
		if (changed) {
			SetUpdateBits(PlayerUpdateBits::PlayerBits);
		}
	}

	void Player::ResetOverdrive() {
		mOverdrive = OverdriveMeter {};
		if (Config::GetBool(ConfigKey::CONFIG_OVERDRIVE)) {
			mOverdrive.locked = OverdriveMeter::LockedAtStart(mChainProgression, Config::GetBool(ConfigKey::CONFIG_ABILITY_UNLOCKS),
				Config::GetBool(ConfigKey::CONFIG_OVERDRIVE_UNLOCKED));
		} else {
			// As before overdrive was built: an empty, unlocked meter that nothing moves.
			mOverdrive.energy = 0.f;
		}
		SyncOverdrive();
		// The first update carries all three, whatever they were.
		mDataBits.set(PlayerDataBits::EnergyPoints);
		mDataBits.set(PlayerDataBits::IsCharged);
		mDataBits.set(PlayerDataBits::LockOverdrive);
		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}

	void Player::UnlockOverdrive() {
		if (!Config::GetBool(ConfigKey::CONFIG_OVERDRIVE)) {
			return;
		}
		// A running overdrive is left to run out (the client's native only writes the lock and the meter).
		if (mOverdrive.active) {
			mOverdrive.locked = false;
		} else {
			mOverdrive.Unlock();
		}
		SyncOverdrive();
	}

	bool Player::CanUseOverdrive() const {
		return Config::GetBool(ConfigKey::CONFIG_OVERDRIVE) && mOverdrive.CanUse();
	}

	bool Player::AddOverdriveKill(float buildup) {
		if (!Config::GetBool(ConfigKey::CONFIG_OVERDRIVE) || !mOverdrive.OnKill(buildup)) {
			return false;
		}
		SyncOverdrive();
		return true;
	}

	bool Player::StartOverdrive() {
		if (!Config::GetBool(ConfigKey::CONFIG_OVERDRIVE) || !mOverdrive.Start()) {
			return false;
		}
		SyncOverdrive();
		return true;
	}

	bool Player::TickOverdrive(float seconds, float duration) {
		if (!mOverdrive.active) {
			return false;
		}
		const bool ended = mOverdrive.Tick(seconds, duration);
		SyncOverdrive();
		return ended;
	}

	bool Player::EndOverdrive() {
		if (!mOverdrive.End()) {
			return false;
		}
		SyncOverdrive();
		return true;
	}

	void Player::SetCameraLocked(bool locked) {
		if (mLockCamera != locked) {
			mLockCamera = locked;
			mDataBits.set(PlayerDataBits::LockCamera);
			SetUpdateBits(PlayerUpdateBits::PlayerBits);
		}
	}

	void Player::Setup() {
		SetStatus(0, 0.f);

		mbDataSetup = false;
		mTeam = 1;
		mPlayerOnlineId = mUser->get_id();
		mLockCamera = false;
		ResetAbilityUnlocks(); // abilities usable on the HUD, squad abilities included
		ResetOverdrive();
		ResetCrystalLock();
		mLockedDeckIndexMin = 0xFF; // num creatures shown in squad

		// The committed level, DNA and XP, read under the reward mailbox's mutex (the HTTP thread's commit
		// writes them).
		const auto accountData = mUser->get_rewards().View(mUser->get_account());
		mAvatarLevel = XpTable::NormaliseLevel(accountData.level);
		mDNA = accountData.dna;

		// Total XP, which the client turns into a level and a fill with its own table (game/xptable.h).
		// It was sent as a fraction of the level, from a table one row past the client's, in uint32
		// arithmetic that wrapped at level 100 (1.0000023).
		mAvatarXP = XpTable::AvatarXpField(accountData.level, accountData.xp);

		mDataBits.set(PlayerDataBits::DataSetup);
		mDataBits.set(PlayerDataBits::Team);
		mDataBits.set(PlayerDataBits::PlayerOnlineId);
		mDataBits.set(PlayerDataBits::LockCamera);
		mDataBits.set(PlayerDataBits::LockDeckIndexMin);
		mDataBits.set(PlayerDataBits::Level);
		mDataBits.set(PlayerDataBits::DNA);
		mDataBits.set(PlayerDataBits::Experience);
	}

	void Player::GetStatus(uint32_t& status, float& progress) const {
		status = mStatus;
		progress = mStatusProgress;
	}

	void Player::SetStatus(uint32_t status, float progress) {
		mStatus = status;
		mStatusProgress = progress;

		mDataBits.set(PlayerDataBits::Status);
		mDataBits.set(PlayerDataBits::StatusProgress);

		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}

	ObjectPtr Player::GetCharacterObject(uint32_t index) const {
		if (index >= mCharacterObjects.size()) {
			return nullptr;
		}
		return mCharacterObjects[index];
	}

	ObjectPtr Player::GetDeployedCharacterObject() const {
		return GetCharacterObject(GetCurrentDeckIndex());
	}

	bool Player::SwapCharacter(uint32_t index) {
		// TODO: cooldown checks, etc etc
		mCurrentDeckIndex = index;
		mDataBits.set(PlayerDataBits::CurrentDeckIndex);

		SetUpdateBits(PlayerUpdateBits::PlayerBits);
		return true;
	}

	bool Player::SyncCharacterData() {
		const auto& characterObject = GetDeployedCharacterObject();
		if (!characterObject) {
			return false;
		}

		auto characterIndex = GetCurrentDeckIndex();
		auto& characterData = mCharacterData[characterIndex];
		characterData.SetHealth(characterObject->GetHealth());
		characterData.SetMaxHealth(characterObject->GetMaxHealth());
		characterData.SetMana(characterObject->GetMana());
		characterData.SetMaxMana(characterObject->GetMaxMana());

		// TODO: update attributes
		// characterData.mPartAttributes

		SetUpdateBits(PlayerUpdateBits::CharacterBits << characterIndex);
		return true;
	}

	SporeNet::SquadPtr Player::GetSquad() const {
		return mSquad;
	}

	void Player::SetSquad(const SporeNet::SquadPtr& squad) {
		mSquad = squad;

		mCurrentDeckIndex = 0;
		mQueuedDeckIndex = 0;

		if (mSquad) {
			// mDeckScore = mSquad->GetScore();

			uint32_t creatureIndex = 0;
			for (uint32_t creatureId : mSquad->GetCreatureIds()) {
				Character character;

				// TODO: save/calculate health and "power"
				character.SetMaxHealth(200.0f);
				character.SetHealth(character.GetMaxHealth());
				character.SetMaxMana(200.0f);
				character.SetMana(character.GetMaxMana());

				const auto& creature = mUser->GetCreatureById(creatureId);
				if (creature) {
					character.SetNoun(creature->GetNoun());
					character.SetVersion(creature->GetVersion());
					character.SetCreatureType(static_cast<uint32_t>(creature->GetType()));
					character.SetGearScore(creature->GetGearScore());
					character.SetGearScoreFlattened(creature->GetGearScoreFlattened());
				} else {
					character.SetNoun(0);
					character.SetVersion(0);
					character.SetCreatureType(static_cast<uint32_t>(SporeNet::CreatureType::Unknown));
					character.SetGearScore(0.f);
					character.SetGearScoreFlattened(0.f);
				}

				SetCharacter(std::move(character), creatureIndex);
				creatureIndex++;
			}
		} else {
			mDeckScore = 0;
		}

		mDataBits.set(PlayerDataBits::CurrentDeckIndex);
		mDataBits.set(PlayerDataBits::QueuedDeckIndex);
		mDataBits.set(PlayerDataBits::DeckScore);

		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}

	const Character& Player::GetCharacter(uint32_t index) const {
		return mCharacterData[index];
	}

	void Player::SetCharacter(Character&& character, uint32_t index) {
		if (index >= mCharacterData.size()) {
			return;
		}

		auto& characterRef = mCharacterData[index];
		characterRef = std::move(character);

		auto& characterObject = mCharacterObjects[index];
		if (characterRef.mNounId != 0) {
			characterObject = mInstance.GetObjectManager().Create(characterRef.mNounId);
		} else {
			characterObject = nullptr;
		}

		if (characterObject) {
			// characterRef.mAssetId = characterObject->GetId();
			characterRef.mAssetId = characterObject->GetAssetId();
			characterRef.mAbilityPoints = 10;
			characterRef.mAbilityRanks.fill(1);

			characterObject->SetAttributeValue(AttributeType::MaxHealth, characterRef.GetMaxHealth());
			characterObject->SetAttributeValue(AttributeType::MaxMana, characterRef.GetMaxMana());
			characterObject->SetHealth(characterRef.GetHealth());
			characterObject->SetMana(characterRef.GetMana());

			characterObject->SetTeam(mTeam);
			characterObject->SetHasCollision(true);
			characterObject->SetPlayerIndex(mPlayerIndex);
		} else {
			characterRef.mAssetId = 0;
		}

		SetUpdateBits(PlayerUpdateBits::CharacterBits << index);
	}

	void Player::ResetCrystalLock() {
		// 1-3 (chain level 3) is where the tutorial unlocks them.
		constexpr uint32_t unlockLevelIndex = 3;
		const bool gate = Config::GetBool(ConfigKey::CONFIG_CATALYST_GATE);
		mbLockedCrystals = gate && Config::GetBool(ConfigKey::CONFIG_ABILITY_UNLOCKS) && mChainProgression < unlockLevelIndex;
		// The account's slots, read under the reward mailbox's mutex as the level and DNA are.
		mCatalystSlots = gate ? std::clamp<uint32_t>(mUser->get_rewards().View(mUser->get_account()).unlockCatalysts, 1, 9) : 9;
		mDataBits.set(PlayerDataBits::LockCrystals);
		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}

	void Player::UnlockCrystals() {
		if (mbLockedCrystals) {
			mbLockedCrystals = false;
			mDataBits.set(PlayerDataBits::LockCrystals);
			SetUpdateBits(PlayerUpdateBits::PlayerBits);
		}
	}

	uint32_t Player::GetOpenCatalystSlot() const {
		for (uint32_t i = 0; i < std::min<uint32_t>(mCatalystSlots, static_cast<uint32_t>(mCatalysts.size())); ++i) {
			if (mCatalysts[i].GetNounId() == 0) {
				return i;
			}
		}
		return 0xFFFFFFFF;
	}

	Catalyst Player::GetCatalyst(uint32_t index) const {
		if (mCatalysts.size() < index) {
			return Catalyst();
		}
		return mCatalysts[index];
	}

	void Player::SetCatalyst(const Catalyst& catalyst, uint32_t index) {
		if (index < mCatalysts.size()) {
			mCatalysts[index] = catalyst;
			SetUpdateBits(PlayerUpdateBits::CrystalBits << index);

			// This crashes the client, probably because it updates raw data and not reflection dataa
			// mDataBits.set(PlayerDataBits::CrystalData);

			UpdateCatalystBonuses();
		}
	}

	uint16_t Player::GetUpdateBits() const {
		return mUpdateBits;
	}

	void Player::SetUpdateBits(uint16_t bits) {
		mUpdateBits |= bits;
	}

	void Player::ResetUpdateBits() {
		mUpdateBits = 0;
		mDataBits.reset();
		for (auto& character : mCharacterData) {
			character.ResetUpdateBits();
		}
	}

	void Player::WriteTo(RakNet::BitStream& stream) const {
		using RakNet::bytes_to_bits;
		using RakNet::ReallocateStream;

		constexpr auto size = bytes_to_bits(0x14B8);

		auto writeOffset = ReallocateStream(stream, size);

		stream.SetWriteOffset(writeOffset);
		Write(stream, mbDataSetup);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x0004));
		Write(stream, mStatus);
		Write(stream, mStatusProgress);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x000C));
		Write(stream, mCurrentDeckIndex);
		Write(stream, mQueuedDeckIndex);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x0018));
		for (const auto& character : mCharacterData) {
			character.WriteTo(stream);
		}

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x1278));
		Write(stream, mPlayerIndex);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x1280));
		Write(stream, mPlayerOnlineId);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x12DC));
		Write(stream, mTeam);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x12E0));
		Write(stream, mCurrentCreatureId);
		Write(stream, mEnergyPoints);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x12EC));
		Write(stream, mbIsCharged);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x12F0));
		Write(stream, mDNA);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x12F8));
		Write(stream, mAvatarXP);
		Write(stream, mAvatarLevel);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x1304));
		Write(stream, mChainProgression);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x133C));
		for (const auto& catalyst : mCatalysts) {
			catalyst.WriteTo(stream);
		}

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x13CC));
		for (auto bonus : mCatalystBonuses) {
			Write(stream, bonus);
		}

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x1408));
		Write(stream, mLockCamera);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x140C));
		Write(stream, mDeckScore);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x1414));
		Write(stream, mbLockedOverdrive);
		Write(stream, mbLockedCrystals);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x1418));
		Write(stream, mLockedAbilityMin);

		stream.SetWriteOffset(writeOffset + bytes_to_bits(0x1420));
		Write(stream, mLockedDeckIndexMin);

		stream.SetWriteOffset(writeOffset + size);
	}

	void Player::WriteReflection(RakNet::BitStream& stream) const {
		RakNet::reflection_serializer<24> reflector(stream);
		reflector.begin();
		if (mDataBits.any()) {
			if (mDataBits.test(0)) { reflector.write<0>(mbDataSetup); }
			if (mDataBits.test(1)) { reflector.write<1>(mCurrentDeckIndex); }
			if (mDataBits.test(2)) { reflector.write<2>(mQueuedDeckIndex); }
			// Field 3 (the heroes) is never sent. The client reads it as 3 records of 0x5e8 bytes, and a
			// raw record holds the noun as a pointer, so sending it broke the hero nouns and every field
			// after it. Each hero goes in its own character update instead.
			if (mDataBits.test(4)) { reflector.write<4>(mPlayerIndex); }
			if (mDataBits.test(5)) { reflector.write<5>(mTeam); }
			if (mDataBits.test(6)) { reflector.write<6>(mPlayerOnlineId); }
			if (mDataBits.test(7)) { reflector.write<7>(mStatus); }
			if (mDataBits.test(8)) { reflector.write<8>(mStatusProgress); }
			if (mDataBits.test(9)) { reflector.write<9>(mCurrentCreatureId); }
			if (mDataBits.test(10)) { reflector.write<10>(mEnergyPoints); }
			if (mDataBits.test(11)) { reflector.write<11>(mbIsCharged); }
			if (mDataBits.test(12)) { reflector.write<12>(mDNA); }
			if (mDataBits.test(13)) { reflector.write<13>(mCatalysts); }
			if (mDataBits.test(14)) { reflector.write<14>(mCatalystBonuses); }
			if (mDataBits.test(15)) { reflector.write<15>(mAvatarLevel); }
			if (mDataBits.test(16)) { reflector.write<16>(mAvatarXP); }
			if (mDataBits.test(17)) { reflector.write<17>(mChainProgression); }
			if (mDataBits.test(18)) { reflector.write<18>(mLockCamera); }
			if (mDataBits.test(19)) { reflector.write<19>(mbLockedOverdrive); }
			if (mDataBits.test(20)) { reflector.write<20>(mbLockedCrystals); }
			if (mDataBits.test(21)) { reflector.write<21>(mLockedAbilityMin); }
			if (mDataBits.test(22)) { reflector.write<22>(mLockedDeckIndexMin); }
			if (mDataBits.test(23)) { reflector.write<23>(mDeckScore); }
		}
		reflector.end();
	}

	bool Player::NeedUpdate() const {
		return (mUpdateBits & PlayerUpdateBits::Mask) || mDataBits.any();
	}

	void Player::UpdateCatalystBonuses() {
		constexpr size_t GRID_SIZE = 3;
		constexpr size_t MIDDLE_SLOT = 4;

		const Catalyst* catalyst;
		for (size_t i = 0; i < GRID_SIZE; ++i) {
			size_t index = i * GRID_SIZE;

			catalyst = &mCatalysts[index];
			mCatalystBonuses[i] = catalyst->MatchingColor(mCatalysts[index + 1]) && catalyst->MatchingColor(mCatalysts[index + 2]);

			catalyst = &mCatalysts[i];
			mCatalystBonuses[i + GRID_SIZE] = catalyst->MatchingColor(mCatalysts[i + (GRID_SIZE * 1)]) && catalyst->MatchingColor(mCatalysts[i + (GRID_SIZE * 2)]);
		}

		// Diagonals
		catalyst = &mCatalysts[MIDDLE_SLOT];
		mCatalystBonuses[6] = catalyst->MatchingColor(mCatalysts[0]) && catalyst->MatchingColor(mCatalysts[8]);
		mCatalystBonuses[7] = catalyst->MatchingColor(mCatalysts[2]) && catalyst->MatchingColor(mCatalysts[6]);

		mDataBits.set(PlayerDataBits::CrystalBonuses);
		SetUpdateBits(PlayerUpdateBits::PlayerBits);
	}
}
