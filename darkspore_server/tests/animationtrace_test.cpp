
// Include
#include "game/animationtrace.h"

#include <doctest/doctest.h>

#include <string>

TEST_CASE("an NPC's animation is traced once per state, with its repeats counted") {
	Game::AnimationTrace trace;
	const auto first = trace.Line(12, "ZelemBasicHybrid.Noun", false, 100, false, 1.f, 0);
	REQUIRE(first);
	CHECK(*first == "ANIM object=12 noun=ZelemBasicHybrid.Noun state=100 overlay=0 scale=1.000000 gate=0");

	CHECK_FALSE(trace.Line(12, "ZelemBasicHybrid.Noun", false, 100, false, 1.f, 0));

	const auto next = trace.Line(12, "ZelemBasicHybrid.Noun", false, 200, false, 1.f, 0);
	REQUIRE(next);
	CHECK(*next == "ANIM object=12 noun=ZelemBasicHybrid.Noun state=200 overlay=0 scale=1.000000 gate=0 repeats=1");

	// Another NPC has its own state.
	CHECK(trace.Line(13, "ZelemBasicHybrid.Noun", false, 200, false, 1.f, 0));
}

TEST_CASE("an NPC's overlay is always traced and keeps its state") {
	Game::AnimationTrace trace;
	CHECK(trace.Line(12, "ZelemBasicHybrid.Noun", false, 100, false, 1.f, 0));
	CHECK(trace.Line(12, "ZelemBasicHybrid.Noun", false, 300, true, 1.f, 0));
	CHECK(trace.Line(12, "ZelemBasicHybrid.Noun", false, 300, true, 1.f, 0));
	CHECK_FALSE(trace.Line(12, "ZelemBasicHybrid.Noun", false, 100, false, 1.f, 0));
}

TEST_CASE("a forgotten NPC is traced again") {
	Game::AnimationTrace trace;
	CHECK(trace.Line(12, "ZelemBasicHybrid.Noun", false, 100, false, 1.f, 0));
	trace.Forget(12);
	CHECK(trace.Line(12, "ZelemBasicHybrid.Noun", false, 100, false, 1.f, 0));
}

TEST_CASE("a hero's every send is traced as before") {
	Game::AnimationTrace trace;
	for (int i = 0; i < 2; ++i) {
		const auto line = trace.Line(7, "PC_SN_Tank.Noun", true, 100, false, 1.5f, 3);
		REQUIRE(line);
		CHECK(*line == "ANIM object=7 state=100 overlay=0 scale=1.500000 gate=3");
	}
}
