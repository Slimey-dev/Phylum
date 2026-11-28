
#ifndef _GAME_ORBDROPS_HEADER
#define _GAME_ORBDROPS_HEADER

// Include
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

// Game
namespace Game {
	class DirectorRandom;

	// OrbKind
	// The orb a death drops, numbered as 0x9fb360 returns it.
	enum class OrbKind : uint32_t {
		Health = 1,
		Mana = 2,
		Resurrect = 3
	};

	// OrbTuning
	// The director prop file's orb values (group and instance 0x3b01d7f6 in ServerData.package),
	// which replace the compiled defaults when 0x9cf190 reads the file. Names are from their hashes.
	struct OrbTuning {
		float healthOrbBase = 2.f; // HealthOrbBase, 0x14cb0b8
		float manaOrbBase = 2.f; // ManaOrbBase, 0x14cb0bc
		float healthOrbWeight = 5.f; // HealthOrbWeight, 0x14cb0c0
		float manaOrbWeight = 5.f; // ManaOrbWeight, 0x14cb0c4
		float resurrectOrbTimeS = 30.f; // ResurrectOrbTime, 0x14cb0c8
		uint32_t resurrectOrbMax = 3; // ResurrectOrbMax, 0x14cb0cc
		int32_t resurrectOrbKilled = 20; // ResurrectOrbKilled, 0x14cb0d0 (compiled default 30)
		// INFERRED: the client writes these two but never reads them, so how much a health or mana orb
		// gives is the server's rule. Taken as a share of the maximum, as ResurrectOrbPercentage is.
		float healthOrbPercentage = 0.1f; // HealthOrbPercentage, 0x1164afc (compiled default 0.25)
		float manaOrbPercentage = 0.1f; // ManaOrbPercentage, 0x1164b00 (compiled default 0.25)
		float resurrectOrbPercentage = 0.5f; // ResurrectOrbPercentage, 0x1164b04 (compiled default 0.25)
	};

	// HeroVitals
	// One squad slot as 0x9faae0 reads it. A deployed hero counts only while alive; a reserve hero
	// always counts, from its labs record, a dead one with health 0. mana is 0 without a mana pool.
	struct HeroVitals {
		bool counted = false;
		float health = 0.f; // health / maxHealth
		float mana = 0.f; // mana / maxMana
	};

	// SquadVitals
	// The average health and mana fractions of every counted hero.
	struct SquadVitals {
		float health = 0.f;
		float mana = 0.f;
	};

	// One slot's entry for 0x9faae0, from the deployed hero's object or a reserve hero's labs record.
	// The deployed hero counts only while its health is above 0; a reserve hero always counts. A
	// share with a maximum of 0 is 0.
	HeroVitals SlotVitals(bool deployed, float health, float maxHealth, float mana, float maxMana);

	// 0x9faae0: the mean of the counted entries, {0, 0} when none counts.
	SquadVitals AverageVitals(std::span<const HeroVitals> heroes);

	// The orb drop's scale for a difficulty (0x9ce140): table[difficulty - 1], and 1.0 when the table
	// is shorter than the difficulty or empty. Not clamped to the table's end.
	float OrbScaleAt(const std::vector<float>& table, uint32_t difficulty);

	// ResurrectOrbGate
	// The director's resurrect orb state (director +0x488 to +0x4ac) and its rule (0x9faf90).
	class ResurrectOrbGate {
		public:
			// INFERRED writer: the client never writes the death time or the kill counts; EA's server did.
			// The death time (+0x498) and the kill count at that death (+0x4a0).
			void OnHeroDeath(uint64_t nowMs);

			// INFERRED writer: one more enemy killed in the level (+0x488).
			void OnKill();

			// 0x9faf90: a hero died (+0x498 not 0), fewer than ResurrectOrbMax orbs dropped (+0x4a8), more
			// than ResurrectOrbTime since the death, and more than ResurrectOrbKilled kills since it. When it
			// passes, the death is cleared, so the next resurrect orb needs a new death.
			bool Open(uint64_t nowMs, const OrbTuning& tuning);

			// One more resurrect orb dropped (0x9fb360 adds 1 to +0x4a8).
			void OnDropped();

			uint64_t GetLastDeathMs() const { return mLastDeathMs; }
			// For the checks: the death happened ms earlier. Nothing when there is no death.
			void AgeDeathForCheck(uint64_t ms);
			uint32_t Dropped() const { return mDropped; }
			int32_t Kills() const { return mKills; }

			void Reset();

		private:
			uint64_t mLastDeathMs = 0; // +0x498
			int64_t mKillsAtDeath = 0; // +0x4a0
			int32_t mKills = 0; // +0x488
			uint32_t mDropped = 0; // +0x4a8
	};

	// 0x9fb360: health or mana, weighted by how hurt the squads are, with one Unit() draw. A health orb
	// becomes a resurrect orb when the gate is open, which counts it.
	OrbKind ChooseOrb(const SquadVitals& vitals, const OrbTuning& tuning, ResurrectOrbGate& gate, uint64_t nowMs,
		DirectorRandom& random);

	// The orb part of a death drop (0x9ce140): points = (int)(challenge * scale); while points > 0, one
	// Below(100) draw, an orb when the draw is below points, then points -= 100. So floor(points / 100)
	// sure orbs and one more at (points mod 100) percent. Each orb's kind is ChooseOrb's.
	std::vector<OrbKind> RollDeathOrbs(int32_t challenge, float scale, const SquadVitals& vitals, const OrbTuning& tuning,
		ResurrectOrbGate& gate, uint64_t nowMs, DirectorRandom& random);

	// INFERRED: what a health or mana orb gives: max * percentage * (1 + orbEffectiveness), as the
	// resurrect orb's heal (0xa082c0), capped at what is missing. Nothing when full or without a pool.
	std::optional<float> OrbRestore(float current, float max, float percentage, float orbEffectiveness);

	// OrbScatter
	// Where the orbs of one drop land (0x9cbde0): rings 2.5 m apart around the drop point, each with
	// min(32, int(r * pi)) slots taken in shuffled order, the radius jittered by up to a quarter ring.
	// A point is kept only if the snap puts it within 1 m of the asked point on the ground plane.
	// After 4 rings it gives the centre. APPROXIMATE: the client turns a slot into a point with a
	// rotation and start angle not yet read; here slot i of n is at angle 2 pi i / n from +X.
	class OrbScatter {
		public:
			using Snap = std::function<std::optional<glm::vec3>(const glm::vec3&)>;

			OrbScatter(const glm::vec3& center, Snap snap);

			glm::vec3 Next(DirectorRandom& random);

		private:
			Snap mSnap;
			glm::vec3 mCenter;
			std::vector<uint32_t> mSlots;
			float mRadius = 0.f;
			uint32_t mSlotCount = 0;
			int32_t mRings = 0;
	};
}

#endif
