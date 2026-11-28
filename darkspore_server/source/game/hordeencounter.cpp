// Include
#include "hordeencounter.h"

#include <algorithm>

// Game
namespace Game {
	HordeWavePlan PlanHordeWaves(int32_t waveOverride, int32_t challengeOverride, int32_t tunedWaves) {
		HordeWavePlan plan;
		plan.waves = std::max(waveOverride > 0 ? waveOverride : tunedWaves, 1);
		plan.budget = challengeOverride > 0 ? challengeOverride : hordeDefaultBudget;
		return plan;
	}

	HordeEncounter::HordeEncounter(HordeWavePlan plan, EncounterLeader leader) : mPlan(plan), mLeaderTiming(leader) {
		mPlan.waves = std::max(mPlan.waves, 1);
	}

	bool HordeEncounter::Configure(HordeWavePlan plan, EncounterLeader leader) {
		if (mPhase != Phase::Armed) {
			return false;
		}
		mPlan = plan;
		mPlan.waves = std::max(mPlan.waves, 1);
		mLeaderTiming = leader;
		return true;
	}

	bool HordeEncounter::Start(uint64_t nowMs) {
		if (mPhase != Phase::Armed) {
			return false;
		}

		mPhase = Phase::Incoming;
		mWave = 1;
		mSpawnAt = nowMs + hordeWaveDelayMs;
		mAnnounce = Announces(mWave);
		return true;
	}

	void HordeEncounter::AddSpawner(uint32_t markerId) {
		if (std::ranges::find(mSpawners, markerId) == mSpawners.end()) {
			mSpawners.push_back(markerId);
		}
	}

	const std::vector<uint32_t>& HordeEncounter::GetSpawners() const {
		return mSpawners;
	}

	void HordeEncounter::AddMember(uint32_t objectId) {
		if (objectId != 0 && std::ranges::find(mMembers, objectId) == mMembers.end()) {
			mMembers.push_back(objectId);
		}
	}

	void HordeEncounter::SetLeader(uint32_t objectId) {
		mLeader = objectId;
	}

	HordeEncounter::Step HordeEncounter::Update(uint64_t nowMs, const std::function<bool(uint32_t)>& isGone) {
		Step step;
		switch (mPhase) {
			case Phase::Armed:
			case Phase::Done:
				return step;

			case Phase::Incoming:
				step.incoming = mAnnounce;
				mAnnounce = false;
				if (nowMs < mSpawnAt) {
					return step;
				}

				step.spawnWave = mWave;
				if (!mLeaderSpawned) {
					const bool lastWave = mWave >= mPlan.waves;
					if ((mLeaderTiming == EncounterLeader::WithLastWave && lastWave) ||
						(mLeaderTiming == EncounterLeader::AtStart && mWave == 1)) {
						step.spawnLeader = true;
						mLeaderSpawned = true;
					}
				}
				mPhase = Phase::Fighting;
				return step;

			case Phase::Fighting:
				break;
		}

		std::erase_if(mMembers, [&isGone](uint32_t id) { return isGone(id); });
		if (!mMembers.empty()) {
			return step;
		}

		if (mWave < mPlan.waves) {
			++mWave;
			mPhase = Phase::Incoming;
			mSpawnAt = nowMs + hordeWaveDelayMs;
			step.incoming = Announces(mWave);
			return step;
		}

		// The last wave is gone; a leader that never came, or could not be made, does not hold it up.
		const bool leaderGone = mLeaderTiming == EncounterLeader::None || mLeader == 0 || isGone(mLeader);
		if (!leaderGone) {
			return step;
		}

		mPhase = Phase::Done;
		step.done = true;
		return step;
	}

	bool HordeEncounter::Announces(int32_t wave) const {
		return wave == 1 || wave == mPlan.waves;
	}

	HordeEncounter::Phase HordeEncounter::GetPhase() const {
		return mPhase;
	}

	int32_t HordeEncounter::GetWave() const {
		return mWave;
	}

	const HordeWavePlan& HordeEncounter::GetPlan() const {
		return mPlan;
	}

	EncounterLeader HordeEncounter::GetLeaderTiming() const {
		return mLeaderTiming;
	}

	uint32_t HordeEncounter::GetLeader() const {
		return mLeader;
	}

	size_t HordeEncounter::GetMemberCount() const {
		return mMembers.size();
	}

	bool HordeEncounter::IsStarted() const {
		return mPhase != Phase::Armed;
	}

	bool HordeEncounter::IsDone() const {
		return mPhase == Phase::Done;
	}

	bool HordeEncounter::IsActive() const {
		return mPhase == Phase::Incoming || mPhase == Phase::Fighting;
	}

	bool HordeEncounter::HasWaveRunning() const {
		return IsActive();
	}

	bool HordeEncounter::IsLeaderSpawned() const {
		return mLeaderSpawned;
	}
}
