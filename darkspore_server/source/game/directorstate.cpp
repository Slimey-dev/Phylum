// Include
#include "directorstate.h"

// Game
namespace Game {
	namespace {
		void Put(std::vector<uint8_t>& bytes, bool value) {
			bytes.push_back(value ? 1 : 0);
		}

		void Put(std::vector<uint8_t>& bytes, uint32_t value) {
			for (int shift = 0; shift < 32; shift += 8) {
				bytes.push_back(static_cast<uint8_t>(value >> shift));
			}
		}
	}

	std::vector<uint8_t> EncodeDirectorState(const DirectorStateFields& fields, uint8_t mask) {
		mask &= DirectorStateBits::All;

		std::vector<uint8_t> bytes { mask };
		if (mask & DirectorStateBits::BossSpawned) { Put(bytes, fields.bossSpawned); }
		if (mask & DirectorStateBits::BossHorde) { Put(bytes, fields.bossHorde); }
		if (mask & DirectorStateBits::CaptainSpawned) { Put(bytes, fields.captainSpawned); }
		if (mask & DirectorStateBits::BossComplete) { Put(bytes, fields.bossComplete); }
		if (mask & DirectorStateBits::HordeSpawned) { Put(bytes, fields.hordeSpawned); }
		if (mask & DirectorStateBits::BossId) { Put(bytes, fields.bossId); }
		if (mask & DirectorStateBits::ActiveHordeWaves) { Put(bytes, static_cast<uint32_t>(fields.activeHordeWaves)); }
		return bytes;
	}

	// DirectorStateTracker
	const DirectorStateFields& DirectorStateTracker::Get() const {
		return mFields;
	}

	template<typename T>
	void DirectorStateTracker::Set(T& field, T value, uint8_t bit) {
		if (field != value) {
			field = value;
			mChanged |= bit;
		}
	}

	void DirectorStateTracker::SetBossSpawned(bool value) {
		Set(mFields.bossSpawned, value, DirectorStateBits::BossSpawned);
	}

	void DirectorStateTracker::SetBossHorde(bool value) {
		Set(mFields.bossHorde, value, DirectorStateBits::BossHorde);
	}

	void DirectorStateTracker::SetCaptainSpawned(bool value) {
		Set(mFields.captainSpawned, value, DirectorStateBits::CaptainSpawned);
	}

	void DirectorStateTracker::SetBossComplete(bool value) {
		Set(mFields.bossComplete, value, DirectorStateBits::BossComplete);
	}

	void DirectorStateTracker::SetHordeSpawned(bool value) {
		Set(mFields.hordeSpawned, value, DirectorStateBits::HordeSpawned);
	}

	void DirectorStateTracker::SetBossId(uint32_t value) {
		Set(mFields.bossId, value, DirectorStateBits::BossId);
	}

	void DirectorStateTracker::SetActiveHordeWaves(int32_t value) {
		Set(mFields.activeHordeWaves, value, DirectorStateBits::ActiveHordeWaves);
	}

	uint8_t DirectorStateTracker::TakeChanges() {
		const uint8_t changed = mChanged;
		mChanged = 0;
		return changed;
	}

	bool DirectorStateTracker::HasChanges() const {
		return mChanged != 0;
	}
}
