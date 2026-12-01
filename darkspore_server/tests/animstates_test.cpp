
#include <doctest/doctest.h>

#include "game/animstates.h"
#include "utils/functions.h"

#include <vector>

using Game::AnimStates;
using Game::DeathAnimationResends;

TEST_CASE("the animation state table tells which deaths wait for another animation") {
	const auto states = AnimStates::Parse(
		"gen_death_melee\t1\t0\n"
		"zlm_minn_sp_3_death_melee\t0\t0\r\n"
		"zlm_minn_tc_2_death_melee\t1\t1\n"
		"broken line\n"
		"\t0\t0\n"
		"odd_state\t0\t1");

	CHECK(states.Count() == 4);
	CHECK(states.CanBeSentAgain(utils::hash_id("zlm_minn_sp_3_death_melee")));
	// It interrupts by itself.
	CHECK_FALSE(states.CanBeSentAgain(utils::hash_id("gen_death_melee")));
	// A repeat would restart it.
	CHECK_FALSE(states.CanBeSentAgain(utils::hash_id("zlm_minn_tc_2_death_melee")));
	CHECK_FALSE(states.CanBeSentAgain(utils::hash_id("odd_state")));
	// Not in the table: left alone.
	CHECK_FALSE(states.CanBeSentAgain(utils::hash_id("unknown_state")));
	CHECK_FALSE(AnimStates().CanBeSentAgain(utils::hash_id("zlm_minn_sp_3_death_melee")));
}

TEST_CASE("a waiting death is sent again every 300 ms for 2.1 s") {
	DeathAnimationResends resends;
	resends.Add(7, 99, 1000);

	std::vector<uint64_t> sentAt;
	for (uint64_t now = 1000; now <= 4000; now += 50) {
		resends.Update(now, [](uint32_t, uint32_t) { return true; }, [&](uint32_t id, uint32_t state) {
			CHECK(id == 7);
			CHECK(state == 99);
			sentAt.push_back(now);
		});
	}
	CHECK(sentAt == std::vector<uint64_t> { 1300, 1600, 1900, 2200, 2500, 2800, 3100 });
	CHECK(resends.Count() == 0);
}

TEST_CASE("a body that is gone, revived or animated anew gets no more deaths") {
	DeathAnimationResends resends;
	resends.Add(7, 99, 0);
	resends.Add(8, 99, 0);
	int sent = 0;
	resends.Update(400, [](uint32_t id, uint32_t) { return id != 7; }, [&](uint32_t id, uint32_t) {
		CHECK(id == 8);
		++sent;
	});
	CHECK(sent == 1);
	CHECK(resends.Count() == 1);

	// A second death of the same body replaces the first.
	resends.Add(8, 100, 500);
	CHECK(resends.Count() == 1);
	resends.Forget(8);
	CHECK(resends.Count() == 0);
}
