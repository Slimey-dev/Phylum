
// Include
#include "orbdrops.h"
#include "director.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

// Game
namespace Game {
	HeroVitals SlotVitals(bool deployed, float health, float maxHealth, float mana, float maxMana) {
		const auto share = [](float value, float max) {
			return max > 0.f ? value / max : 0.f;
		};
		HeroVitals hero;
		hero.counted = !deployed || health > 0.f;
		hero.health = share(health, maxHealth);
		hero.mana = share(mana, maxMana);
		return hero;
	}

	SquadVitals AverageVitals(std::span<const HeroVitals> heroes) {
		SquadVitals sum;
		uint32_t count = 0;
		for (const auto& hero : heroes) {
			if (hero.counted) {
				sum.health += hero.health;
				sum.mana += hero.mana;
				++count;
			}
		}
		if (count == 0) {
			return {};
		}
		sum.health /= static_cast<float>(count);
		sum.mana /= static_cast<float>(count);
		return sum;
	}

	float OrbScaleAt(const std::vector<float>& table, uint32_t difficulty) {
		if (difficulty == 0 || table.empty() || table.size() < difficulty) {
			return 1.f;
		}
		return table[difficulty - 1];
	}

	// ResurrectOrbGate
	void ResurrectOrbGate::OnHeroDeath(uint64_t nowMs) {
		mLastDeathMs = nowMs;
		mKillsAtDeath = mKills;
	}

	void ResurrectOrbGate::AgeDeathForCheck(uint64_t ms) {
		if (mLastDeathMs != 0) {
			mLastDeathMs = mLastDeathMs > ms ? mLastDeathMs - ms : 1;
		}
	}

	void ResurrectOrbGate::OnKill() {
		++mKills;
	}

	bool ResurrectOrbGate::Open(uint64_t nowMs, const OrbTuning& tuning) {
		if (mLastDeathMs == 0 || mDropped >= tuning.resurrectOrbMax) {
			return false;
		}
		const auto wait = static_cast<uint64_t>(std::lround(tuning.resurrectOrbTimeS * 1000.f));
		if (!(mLastDeathMs + wait < nowMs)) {
			return false;
		}
		if (!(tuning.resurrectOrbKilled + mKillsAtDeath < static_cast<int64_t>(mKills))) {
			return false;
		}
		mLastDeathMs = 0;
		return true;
	}

	void ResurrectOrbGate::OnDropped() {
		++mDropped;
	}

	void ResurrectOrbGate::Reset() {
		*this = ResurrectOrbGate();
	}

	OrbKind ChooseOrb(const SquadVitals& vitals, const OrbTuning& tuning, ResurrectOrbGate& gate, uint64_t nowMs,
		DirectorRandom& random) {
		const float healthWeight = (1.f - vitals.health) * tuning.healthOrbWeight + tuning.healthOrbBase;
		const float total = (1.f - vitals.mana) * tuning.manaOrbWeight + tuning.manaOrbBase + healthWeight;
		const float roll = random.Unit();
		if (healthWeight / total <= roll) {
			return OrbKind::Mana;
		}
		if (!gate.Open(nowMs, tuning)) {
			return OrbKind::Health;
		}
		gate.OnDropped();
		return OrbKind::Resurrect;
	}

	std::vector<OrbKind> RollDeathOrbs(int32_t challenge, float scale, const SquadVitals& vitals, const OrbTuning& tuning,
		ResurrectOrbGate& gate, uint64_t nowMs, DirectorRandom& random) {
		std::vector<OrbKind> orbs;
		for (auto points = static_cast<int32_t>(static_cast<float>(challenge) * scale); points > 0; points -= 100) {
			if (static_cast<int32_t>(random.Below(100)) < points) {
				orbs.push_back(ChooseOrb(vitals, tuning, gate, nowMs, random));
			}
		}
		return orbs;
	}

	std::optional<float> OrbRestore(float current, float max, float percentage, float orbEffectiveness) {
		if (max <= 0.f || current >= max) {
			return std::nullopt;
		}
		const float amount = max * percentage * (1.f + orbEffectiveness);
		return std::min(amount, max - std::max(current, 0.f));
	}

	// OrbScatter
	OrbScatter::OrbScatter(const glm::vec3& center, Snap snap) : mSnap(std::move(snap)), mCenter(center) {}

	glm::vec3 OrbScatter::Next(DirectorRandom& random) {
		constexpr float ringStep = 2.5f; // 0x14c6f44
		constexpr float jitter = ringStep * 0.25f; // 0x14c6f40
		constexpr uint32_t maxSlots = 32;
		constexpr int32_t maxRings = 4;
		constexpr float keepDistance = 1.f;
		constexpr float turn = glm::two_pi<float>(); // 0x14cafb4

		while (true) {
			while (mSlots.empty()) {
				if (mRings >= maxRings) {
					return mCenter;
				}
				mRadius += ringStep;
				mSlotCount = std::min(static_cast<uint32_t>(mRadius * turn * 0.5f), maxSlots);
				for (uint32_t i = 0; i < mSlotCount; ++i) {
					mSlots.push_back(i);
				}
				// A Fisher-Yates shuffle. APPROXIMATE: the client's shuffle (0x9cbb60) has its own generator.
				for (size_t i = mSlots.size(); i > 1; --i) {
					std::swap(mSlots[i - 1], mSlots[random.Below(static_cast<uint32_t>(i))]);
				}
				++mRings;
			}

			const auto slot = mSlots.back();
			mSlots.pop_back();
			const float angle = static_cast<float>(slot) * (turn / static_cast<float>(mSlotCount));
			const float radius = random.Unit() * jitter + mRadius;
			const glm::vec3 asked = mCenter + glm::vec3(std::cos(angle) * radius, std::sin(angle) * radius, 0.f);
			const auto snapped = mSnap ? mSnap(asked) : std::optional<glm::vec3>(asked);
			if (!snapped) {
				continue;
			}
			const glm::vec2 offset(snapped->x - asked.x, snapped->y - asked.y);
			if (glm::length(offset) < keepDistance) {
				return *snapped;
			}
		}
	}
}
