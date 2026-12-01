// Include
#include "game/votetimer.h"

#include <doctest/doctest.h>

using namespace Game;

TEST_CASE("VoteTimer counts down from its start") {
	VoteTimer timer;
	CHECK_FALSE(timer.IsRunning());
	CHECK(timer.RemainingSeconds(0) == 0.f);
	timer.Start(1000, VoteKind::BetweenLevels, 150.f);
	CHECK(timer.IsRunning());
	CHECK(timer.RemainingSeconds(1000) == doctest::Approx(150.f));
	CHECK(timer.RemainingSeconds(61000) == doctest::Approx(90.f));
	CHECK(timer.RemainingSeconds(151000) == 0.f);
	CHECK(timer.RemainingSeconds(999999) == 0.f);
}

TEST_CASE("VoteTimer resends once 2 s in, then every 30 s") {
	VoteTimer timer;
	timer.Start(0, VoteKind::BetweenLevels, 150.f);
	CHECK_FALSE(timer.ResendDue(0));
	CHECK_FALSE(timer.ResendDue(1999));
	CHECK(timer.ResendDue(2000));
	CHECK_FALSE(timer.ResendDue(2100));
	CHECK_FALSE(timer.ResendDue(31999));
	CHECK(timer.ResendDue(32000));
	CHECK_FALSE(timer.ResendDue(32001));
	CHECK(timer.ResendDue(62500));
	CHECK_FALSE(timer.ResendDue(150000));
	timer.Stop();
	CHECK_FALSE(timer.ResendDue(152000));
}

TEST_CASE("VoteTimer's end acts once by kind and key") {
	VoteTimer between;
	between.Start(0, VoteKind::BetweenLevels, 1.f);
	CHECK(between.Expired(999, true, true) == VoteTimeout::None);
	CHECK(between.Expired(1000, true, false) == VoteTimeout::CashOut);
	CHECK(between.Expired(2000, true, false) == VoteTimeout::None);

	VoteTimer off;
	off.Start(0, VoteKind::BetweenLevels, 1.f);
	CHECK(off.Expired(1000, false, true) == VoteTimeout::None);

	VoteTimer run;
	run.Start(0, VoteKind::PreRun, 30.f);
	CHECK(run.Expired(30000, true, false) == VoteTimeout::None);
	VoteTimer deploy;
	deploy.Start(0, VoteKind::PreRun, 30.f);
	CHECK(deploy.Expired(30000, true, true) == VoteTimeout::Deploy);

	// Cash Out (or Continue) at the last moment stops it: the timeout does nothing after.
	VoteTimer stopped;
	stopped.Start(0, VoteKind::BetweenLevels, 1.f);
	stopped.Stop();
	CHECK(stopped.Expired(5000, true, true) == VoteTimeout::None);
	CHECK_FALSE(stopped.IsRunning());
}

TEST_CASE("VoteTimer knows its own length") {
	VoteTimer timer;
	timer.Start(5000, VoteKind::PreRun, 30.f);
	CHECK(timer.GetLengthMs() == 30000);
	timer.Start(5000, VoteKind::BetweenLevels, 150.f);
	CHECK(timer.GetLengthMs() == 150000);
	CHECK(timer.GetKind() == VoteKind::BetweenLevels);
}

TEST_CASE("CHAIN_VOTE_SECONDS has a floor of 10 s") {
	CHECK(ClampVoteSeconds(0) == 10);
	CHECK(ClampVoteSeconds(1) == 10);
	CHECK(ClampVoteSeconds(9) == 10);
	CHECK(ClampVoteSeconds(10) == 10);
	CHECK(ClampVoteSeconds(150) == 150);
}
