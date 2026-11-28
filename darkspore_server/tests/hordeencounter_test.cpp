#include <doctest/doctest.h>

#include "game/hordeencounter.h"

#include <set>

using Game::EncounterLeader;
using Game::HordeEncounter;
using Game::HordeWavePlan;
using Game::PlanHordeWaves;

namespace {
	constexpr uint64_t start = 10'000;
	constexpr uint64_t delay = Game::hordeWaveDelayMs;

	// Which creatures are gone, for the encounter to ask.
	struct World {
		std::set<uint32_t> gone;
		bool IsGone(uint32_t id) const { return gone.contains(id); }
		auto Ask() const { return [this](uint32_t id) { return IsGone(id); }; }
	};
}

TEST_CASE("a horde's plan is HordeDifficultyWave and the default budget unless its trigger overrides them") {
	CHECK(PlanHordeWaves(0, 0, 4).waves == 4);
	CHECK(PlanHordeWaves(0, 0, 4).budget == Game::hordeDefaultBudget);
	CHECK(Game::hordeDefaultBudget == 55);
	CHECK(PlanHordeWaves(2, 0, 4).waves == 2);
	CHECK(PlanHordeWaves(0, 120, 4).budget == 120);
	CHECK(PlanHordeWaves(-1, -5, 0).waves == 1);
	CHECK(PlanHordeWaves(-1, -5, 0).budget == Game::hordeDefaultBudget);
}

TEST_CASE("a horde announces its first wave, spawns it 2 s later and moves on once it is gone") {
	World world;
	HordeEncounter horde(PlanHordeWaves(0, 0, 4));
	CHECK_FALSE(horde.IsActive());
	REQUIRE(horde.Start(start));
	CHECK(horde.IsActive());
	CHECK(horde.GetWave() == 1);

	auto step = horde.Update(start, world.Ask());
	CHECK(step.incoming);
	CHECK(step.spawnWave == 0);

	step = horde.Update(start + delay - 1, world.Ask());
	CHECK_FALSE(step.incoming);
	CHECK(step.spawnWave == 0);

	step = horde.Update(start + delay, world.Ask());
	CHECK(step.spawnWave == 1);
	horde.AddMember(101);
	horde.AddMember(102);

	// The wave holds until every member is gone
	step = horde.Update(start + delay + 500, world.Ask());
	CHECK(step.spawnWave == 0);
	CHECK(horde.GetWave() == 1);
	world.gone.insert(101);
	step = horde.Update(start + delay + 600, world.Ask());
	CHECK(horde.GetWave() == 1);
	CHECK(horde.GetMemberCount() == 1);

	world.gone.insert(102);
	step = horde.Update(start + delay + 700, world.Ask());
	CHECK(horde.GetWave() == 2);
	// INFERRED: no banner for the waves between the first and the last
	CHECK_FALSE(step.incoming);
	step = horde.Update(start + 2 * delay + 700, world.Ask());
	CHECK(step.spawnWave == 2);
}

TEST_CASE("four waves at difficulty 1, a banner on the first and the last, then one end") {
	World world;
	HordeEncounter horde(PlanHordeWaves(0, 0, 4));
	horde.Start(start);

	int banners = 0;
	int spawned = 0;
	int ends = 0;
	uint32_t nextId = 1;
	for (uint64_t now = start; now < start + 60'000; now += 250) {
		const auto step = horde.Update(now, world.Ask());
		banners += step.incoming;
		ends += step.done;
		if (step.spawnWave > 0) {
			++spawned;
			CHECK(step.spawnWave == spawned);
			horde.AddMember(nextId);
			// Killed at once
			world.gone.insert(nextId++);
		}
	}
	CHECK(spawned == 4);
	CHECK(banners == 2);
	CHECK(ends == 1);
	CHECK(horde.IsDone());
	CHECK_FALSE(horde.IsActive());
}

TEST_CASE("a horde ends once, even when its last two creatures die in one tick, and runs only once") {
	World world;
	HordeEncounter horde(PlanHordeWaves(1, 0, 4));
	horde.Start(start);
	horde.Update(start + delay, world.Ask());
	horde.AddMember(1);
	horde.AddMember(2);

	world.gone = { 1, 2 };
	CHECK(horde.Update(start + delay + 250, world.Ask()).done);
	CHECK_FALSE(horde.Update(start + delay + 500, world.Ask()).done);
	CHECK_FALSE(horde.Start(start + delay + 750));
	CHECK(horde.IsDone());
}

TEST_CASE("a wave that spawns nothing is over at once, so a horde without creatures still ends") {
	World world;
	HordeEncounter horde(PlanHordeWaves(2, 0, 4));
	horde.Start(start);
	int ends = 0;
	for (uint64_t now = start; now < start + 20'000; now += 250) {
		ends += horde.Update(now, world.Ask()).done;
	}
	CHECK(ends == 1);
}

TEST_CASE("a captain comes with the last wave, and the fight is over when it and its wave are gone") {
	World world;
	HordeEncounter boss(PlanHordeWaves(2, 0, 4), EncounterLeader::WithLastWave);
	boss.Start(start);

	auto step = boss.Update(start + delay, world.Ask());
	CHECK(step.spawnWave == 1);
	CHECK_FALSE(step.spawnLeader);
	boss.AddMember(1);
	world.gone.insert(1);
	step = boss.Update(start + delay + 250, world.Ask());
	CHECK(step.incoming);
	step = boss.Update(start + 2 * delay + 250, world.Ask());
	CHECK(step.spawnWave == 2);
	CHECK(step.spawnLeader);
	boss.AddMember(2);
	boss.SetLeader(99);

	// The wave is gone but the captain stands
	world.gone.insert(2);
	CHECK_FALSE(boss.Update(start + 3 * delay, world.Ask()).done);
	CHECK(boss.IsActive());

	world.gone.insert(99);
	CHECK(boss.Update(start + 3 * delay + 250, world.Ask()).done);
}

TEST_CASE("a planet boss comes with the first wave, and a leader that could not be made does not hold the end") {
	World world;
	HordeEncounter boss(PlanHordeWaves(1, 0, 4), EncounterLeader::AtStart);
	boss.Start(start);
	const auto step = boss.Update(start + delay, world.Ask());
	CHECK(step.spawnWave == 1);
	CHECK(step.spawnLeader);
	boss.SetLeader(0);
	CHECK(boss.Update(start + delay + 250, world.Ask()).done);
}

TEST_CASE("a boss encounter's plan and leader can change only before it starts, and spawners count once") {
	HordeEncounter boss(HordeWavePlan {});
	boss.AddSpawner(5);
	boss.AddSpawner(5);
	boss.AddSpawner(6);
	CHECK(boss.GetSpawners().size() == 2);

	CHECK(boss.Configure(PlanHordeWaves(3, 70, 4), EncounterLeader::WithLastWave));
	CHECK(boss.GetPlan().waves == 3);
	CHECK(boss.GetPlan().budget == 70);
	boss.Start(start);
	CHECK_FALSE(boss.Configure(PlanHordeWaves(1, 0, 4), EncounterLeader::None));
	CHECK(boss.GetLeaderTiming() == EncounterLeader::WithLastWave);
}
