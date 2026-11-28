// Include
#include "game/orbdrops.h"
#include "game/director.h"
#include "game/directortuning.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <array>

using namespace Game;

namespace {
	constexpr SquadVitals fullSquad { 1.f, 1.f };

	// A gate that lets one resurrect orb through at t = 100000.
	ResurrectOrbGate OpenGate() {
		ResurrectOrbGate gate;
		gate.OnHeroDeath(1000);
		for (int i = 0; i < 21; ++i) {
			gate.OnKill();
		}
		return gate;
	}
}

// 0x9ce140: a 1-1 minion (challenge 4) times OrbDifficultyScale 5 is 20 points, one roll at 20%.
TEST_CASE("a 20-point death rolls once at 20%") {
	ResurrectOrbGate gate;
	ScriptedDirectorRandom hit({ 0.f }, { 19 });
	CHECK(RollDeathOrbs(4, 5.f, fullSquad, {}, gate, 0, hit).size() == 1);
	CHECK(hit.PicksLeft() == 0);
	CHECK(hit.Overruns() == 0);

	ScriptedDirectorRandom miss({}, { 20 });
	CHECK(RollDeathOrbs(4, 5.f, fullSquad, {}, gate, 0, miss).empty());
	CHECK(miss.Overruns() == 0);

	// No points, no draw.
	ScriptedDirectorRandom none({}, {});
	CHECK(RollDeathOrbs(0, 5.f, fullSquad, {}, gate, 0, none).empty());
	CHECK(none.Overruns() == 0);
}

// A 1-1 health obelisk: its marker's challenge 100 times 5.
TEST_CASE("500 points drop five sure orbs") {
	ResurrectOrbGate gate;
	ScriptedDirectorRandom random({ 0.f, 0.f, 0.f, 0.f, 0.f }, { 99, 99, 99, 99, 99 });
	CHECK(RollDeathOrbs(100, 5.f, fullSquad, {}, gate, 0, random).size() == 5);
	CHECK(random.Overruns() == 0);
	CHECK(random.PicksLeft() == 0);
	CHECK(random.UnitsLeft() == 0);
}

// The noun's own challenge 150: 7 sure orbs and an eighth at 50%.
TEST_CASE("750 points drop seven plus one at half") {
	ResurrectOrbGate gate;
	ScriptedDirectorRandom hit(std::vector<float>(8, 0.f), { 0, 0, 0, 0, 0, 0, 0, 49 });
	CHECK(RollDeathOrbs(150, 5.f, fullSquad, {}, gate, 0, hit).size() == 8);
	CHECK(hit.Overruns() == 0);

	ScriptedDirectorRandom miss(std::vector<float>(7, 0.f), { 0, 0, 0, 0, 0, 0, 0, 50 });
	CHECK(RollDeathOrbs(150, 5.f, fullSquad, {}, gate, 0, miss).size() == 7);
	CHECK(miss.Overruns() == 0);
}

TEST_CASE("OrbScaleAt gives 1.0 past the table") {
	const std::vector<float> table(72, 5.f);
	CHECK(OrbScaleAt(table, 1) == 5.f);
	CHECK(OrbScaleAt(table, 72) == 5.f);
	CHECK(OrbScaleAt(table, 73) == 1.f);
	CHECK(OrbScaleAt(table, 0) == 1.f);
	CHECK(OrbScaleAt({}, 1) == 1.f);

	const DirectorTuning tuning(table, {});
	CHECK(tuning.GetOrbScale(73) == 1.f);
	CHECK(tuning.GetOrbScale(2) == 5.f);
}

// 0x9fb360: wH = (1 - h) * 5 + 2, total = (1 - m) * 5 + 2 + wH; mana when wH / total <= Unit().
TEST_CASE("a full squad splits health and mana evenly") {
	ResurrectOrbGate gate;
	ScriptedDirectorRandom low({ 0.49f }, {});
	CHECK(ChooseOrb(fullSquad, {}, gate, 0, low) == OrbKind::Health);
	ScriptedDirectorRandom half({ 0.5f }, {});
	CHECK(ChooseOrb(fullSquad, {}, gate, 0, half) == OrbKind::Mana);
}

TEST_CASE("hurt heroes weigh toward health") {
	// 6.5 / 8.5 = 0.7647
	ResurrectOrbGate gate;
	const SquadVitals hurt { 0.1f, 1.f };
	ScriptedDirectorRandom below({ 0.76f }, {});
	CHECK(ChooseOrb(hurt, {}, gate, 0, below) == OrbKind::Health);
	ScriptedDirectorRandom above({ 0.77f }, {});
	CHECK(ChooseOrb(hurt, {}, gate, 0, above) == OrbKind::Mana);
}

// 0x9faae0: a deployed hero counts only alive, a reserve one always, from its labs record.
TEST_CASE("AverageVitals skips a dead deployed hero and counts a dead reserve as 0") {
	const std::array<HeroVitals, 3> squad {
		HeroVitals { false, 0.f, 0.8f },
		HeroVitals { true, 0.f, 0.5f },
		HeroVitals { true, 1.f, 0.f }
	};
	const auto vitals = AverageVitals(squad);
	CHECK(vitals.health == doctest::Approx(0.5f));
	CHECK(vitals.mana == doctest::Approx(0.25f));

	const std::array<HeroVitals, 2> nobody {};
	const auto none = AverageVitals(nobody);
	CHECK(none.health == 0.f);
	CHECK(none.mana == 0.f);
}

// 0x9faae0's slots: the deployed hero from its object counts only above 0 health, a reserve hero
// from its labs record always, a dead one as 0.
TEST_CASE("SlotVitals counts a deployed hero only while alive") {
	const auto deadDeployed = SlotVitals(true, 0.f, 200.f, 50.f, 100.f);
	CHECK_FALSE(deadDeployed.counted);
	CHECK(deadDeployed.mana == doctest::Approx(0.5f));

	const auto hurtDeployed = SlotVitals(true, 1.f, 200.f, 100.f, 100.f);
	CHECK(hurtDeployed.counted);
	CHECK(hurtDeployed.health == doctest::Approx(0.005f));

	const auto deadReserve = SlotVitals(false, 0.f, 200.f, 0.f, 0.f);
	CHECK(deadReserve.counted);
	CHECK(deadReserve.health == 0.f);
	CHECK(deadReserve.mana == 0.f);

	// A dead deployed hero leaves the average to the other two.
	const std::array<HeroVitals, 3> squad { deadDeployed, SlotVitals(false, 100.f, 200.f, 0.f, 0.f), SlotVitals(false, 200.f, 200.f, 0.f, 0.f) };
	CHECK(AverageVitals(squad).health == doctest::Approx(0.75f));
}

// 0x9faf90: a death, more than 30 s, more than 20 kills since it, fewer than 3 dropped.
TEST_CASE("the resurrect gate needs a death, 30 s and 21 kills") {
	const OrbTuning tuning;
	ResurrectOrbGate noDeath;
	for (int i = 0; i < 30; ++i) {
		noDeath.OnKill();
	}
	CHECK_FALSE(noDeath.Open(100000, tuning));

	auto gate = OpenGate();
	CHECK_FALSE(gate.Open(31000, tuning));
	CHECK(gate.Open(31001, tuning));
	// The pass clears the death.
	CHECK(gate.GetLastDeathMs() == 0);
	CHECK_FALSE(gate.Open(100000, tuning));

	ResurrectOrbGate twenty;
	twenty.OnHeroDeath(1000);
	for (int i = 0; i < 20; ++i) {
		twenty.OnKill();
	}
	CHECK_FALSE(twenty.Open(31001, tuning));
	twenty.OnKill();
	CHECK(twenty.Open(31001, tuning));

	// Kills before the death do not count.
	ResurrectOrbGate before;
	for (int i = 0; i < 30; ++i) {
		before.OnKill();
	}
	before.OnHeroDeath(1000);
	CHECK_FALSE(before.Open(100000, tuning));

	// The checks' ageing moves a death back and leaves no death as none.
	ResurrectOrbGate aged;
	aged.AgeDeathForCheck(5000);
	CHECK(aged.GetLastDeathMs() == 0);
	aged.OnHeroDeath(40000);
	aged.AgeDeathForCheck(31000);
	CHECK(aged.GetLastDeathMs() == 9000);

	// At most ResurrectOrbMax, even with a new death.
	auto capped = OpenGate();
	for (int i = 0; i < 3; ++i) {
		capped.OnDropped();
	}
	CHECK_FALSE(capped.Open(100000, tuning));
}

TEST_CASE("a resurrect orb replaces only a health orb") {
	auto gate = OpenGate();
	ScriptedDirectorRandom mana({ 0.99f }, {});
	CHECK(ChooseOrb(fullSquad, {}, gate, 100000, mana) == OrbKind::Mana);
	CHECK(gate.Dropped() == 0);
	CHECK(gate.GetLastDeathMs() == 1000);

	ScriptedDirectorRandom health({ 0.f }, {});
	CHECK(ChooseOrb(fullSquad, {}, gate, 100000, health) == OrbKind::Resurrect);
	CHECK(gate.Dropped() == 1);

	// The next one needs a new death.
	ScriptedDirectorRandom again({ 0.f }, {});
	CHECK(ChooseOrb(fullSquad, {}, gate, 100000, again) == OrbKind::Health);
	CHECK(gate.Dropped() == 1);
}

TEST_CASE("OrbRestore") {
	CHECK(OrbRestore(50.f, 100.f, 0.1f, 0.f).value_or(-1.f) == doctest::Approx(10.f));
	CHECK(OrbRestore(50.f, 100.f, 0.1f, 1.f).value_or(-1.f) == doctest::Approx(20.f));
	CHECK(OrbRestore(95.f, 100.f, 0.1f, 0.f).value_or(-1.f) == doctest::Approx(5.f));
	CHECK_FALSE(OrbRestore(100.f, 100.f, 0.1f, 0.f).has_value());
	CHECK_FALSE(OrbRestore(0.f, 0.f, 0.1f, 0.f).has_value());
}

// 0x9cbde0: the first ring is 2.5 m out with 7 slots (int(2.5 * pi)), jittered by up to 0.625 m;
// a point the snap moves 1 m or more is skipped; after 4 rings it gives the centre.
TEST_CASE("OrbScatter puts orbs on rings and falls back to the centre") {
	const glm::vec3 center(10.f, 20.f, 3.f);
	OrbScatter scatter(center, [](const glm::vec3& point) { return std::optional<glm::vec3>(point); });
	ScriptedDirectorRandom random;
	for (int i = 0; i < 7; ++i) {
		const auto point = scatter.Next(random);
		const float distance = glm::length(glm::vec2(point.x - center.x, point.y - center.y));
		CHECK(distance > 2.499f);
		CHECK(distance < 3.125f);
	}
	// The second ring, 5 m out.
	const auto second = scatter.Next(random);
	CHECK(glm::length(glm::vec2(second.x - center.x, second.y - center.y)) == doctest::Approx(5.f));

	OrbScatter blocked(center, [](const glm::vec3&) { return std::optional<glm::vec3>(); });
	const auto fallback = blocked.Next(random);
	CHECK(fallback == center);
}
