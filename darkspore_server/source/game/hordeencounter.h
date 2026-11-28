#ifndef _GAME_HORDEENCOUNTER_HEADER
#define _GAME_HORDEENCOUNTER_HEADER

// Include
#include <cstdint>
#include <functional>
#include <vector>

// Game
namespace Game {
	// A horde: waves of the director's creatures, one after another, while doors keep the heroes in.
	// The client has none of this (its horde callbacks and ActivateHordeSpawn are stubs, 0x9facb0,
	// 0xa23560), so everything below the wave count is INFERRED from the walkthrough darkspin
	// documented (notes/campaign/1-1/parity.md E17/E18). See docs/director.md.

	// The budget of a horde's group when its trigger gives none. INFERRED: the first of the director
	// ints the client loads and never reads (prop 2dd23a06 at 0x14cb000).
	constexpr int32_t hordeDefaultBudget = 55;

	// From a wave's banner to its creatures. INFERRED: about 2 s in the walkthrough.
	constexpr uint64_t hordeWaveDelayMs = 2000;

	// HordeWavePlan
	struct HordeWavePlan {
		int32_t waves = 1;
		int32_t budget = hordeDefaultBudget;
	};

	// A horde's waves and budget: the trigger's waveOverride and challengeOverride when above 0,
	// else HordeDifficultyWave (tunedWaves) and hordeDefaultBudget. At least one wave.
	HordeWavePlan PlanHordeWaves(int32_t waveOverride, int32_t challengeOverride, int32_t tunedWaves);

	// EncounterLeader
	// When a boss encounter's leader comes. INFERRED: a captain comes with the last wave (Illust's
	// bar shows with the walkthrough's second banner), a planet boss at the start.
	enum class EncounterLeader : uint8_t {
		None,
		WithLastWave,
		AtStart
	};

	// HordeEncounter
	// One horde's state, from its start to its end. The instance feeds it time and asks it which of
	// its creatures are gone; it answers with what to announce and spawn. Waves come one at a time:
	// a banner, the creatures hordeWaveDelayMs later, and the next banner once every creature of the
	// wave is gone. It is over when the last wave and the leader are gone, once.
	class HordeEncounter {
		public:
			enum class Phase : uint8_t {
				Armed,
				Incoming,
				Fighting,
				Done
			};

			struct Step {
				// Show "Horde incoming!" (ClientEvent HordeIncoming). INFERRED: for the first and the
				// last wave only, as the walkthrough shows two banners where the data gives four waves.
				bool incoming = false;
				// The wave to spawn now, from 1; 0 for none.
				int32_t spawnWave = 0;
				bool spawnLeader = false;
				// Over: "Horde defeated!", the trigger's death event, the doors open.
				bool done = false;
			};

			explicit HordeEncounter(HordeWavePlan plan, EncounterLeader leader = EncounterLeader::None);

			// Its waves and leader, decided when it starts. False once it has started.
			bool Configure(HordeWavePlan plan, EncounterLeader leader);

			// False when it started before: an encounter runs once.
			bool Start(uint64_t nowMs);

			// HordeSpawner_Register: a marker the waves spawn around. INFERRED: the lost callback added
			// its spawner to the encounter its event started. A marker is kept once.
			void AddSpawner(uint32_t markerId);
			const std::vector<uint32_t>& GetSpawners() const;

			// A creature of the wave being spawned.
			void AddMember(uint32_t objectId);
			// The leader, once spawned; 0 when it could not be, which counts as gone.
			void SetLeader(uint32_t objectId);

			// isGone says whether a creature is dead, deleted or no more.
			Step Update(uint64_t nowMs, const std::function<bool(uint32_t)>& isGone);

			Phase GetPhase() const;
			int32_t GetWave() const;
			const HordeWavePlan& GetPlan() const;
			EncounterLeader GetLeaderTiming() const;
			uint32_t GetLeader() const;
			size_t GetMemberCount() const;
			// The creatures of the wave being fought.
			const std::vector<uint32_t>& GetMembers() const { return mMembers; }

			bool IsStarted() const;
			bool IsDone() const;
			// From its start until it is over.
			bool IsActive() const;
			// A wave is announced or being fought.
			bool HasWaveRunning() const;
			bool IsLeaderSpawned() const;

		private:
			bool Announces(int32_t wave) const;

			HordeWavePlan mPlan;
			EncounterLeader mLeaderTiming = EncounterLeader::None;
			Phase mPhase = Phase::Armed;

			std::vector<uint32_t> mSpawners;
			std::vector<uint32_t> mMembers;

			uint64_t mSpawnAt = 0;
			uint32_t mLeader = 0;
			int32_t mWave = 0;

			bool mAnnounce = false;
			bool mLeaderSpawned = false;
	};
}

#endif
