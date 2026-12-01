
#include <doctest/doctest.h>

#include "game/overdrive.h"

using Game::OverdriveMeter;

TEST_CASE("overdrive is locked until 2-1 is beaten") {
	CHECK(OverdriveMeter::LockedAtStart(0, true, false));
	CHECK(OverdriveMeter::LockedAtStart(4, true, false));
	CHECK_FALSE(OverdriveMeter::LockedAtStart(5, true, false));
	CHECK_FALSE(OverdriveMeter::LockedAtStart(0, false, false));
	CHECK_FALSE(OverdriveMeter::LockedAtStart(0, true, true));
}

TEST_CASE("the overdrive meter fills by kills and can start when full") {
	OverdriveMeter meter;
	CHECK(meter.energy == doctest::Approx(20.f));
	CHECK_FALSE(meter.CanUse());
	CHECK_FALSE(meter.Start());

	int kills = 0;
	while (meter.OnKill(0.f)) {
		++kills;
	}
	CHECK(kills == 25);
	CHECK(meter.energy == doctest::Approx(100.f));
	CHECK(meter.CanUse());

	meter.locked = true;
	CHECK_FALSE(meter.CanUse());
	meter.locked = false;
	CHECK(meter.Start());
	CHECK(meter.active);
	CHECK_FALSE(meter.CanUse());
	CHECK_FALSE(meter.OnKill(0.f));
}

TEST_CASE("OverdriveBuildup scales a kill's share") {
	OverdriveMeter meter;
	meter.OnKill(1.f);
	CHECK(meter.energy == doctest::Approx(26.6f));
	meter.OnKill(-2.f);
	CHECK(meter.energy == doctest::Approx(26.6f));
}

TEST_CASE("overdrive drains over its time and ends") {
	OverdriveMeter meter;
	meter.Unlock();
	REQUIRE(meter.Start());

	CHECK_FALSE(meter.Tick(7.5f, 0.f));
	CHECK(meter.energy == doctest::Approx(50.f));
	CHECK(meter.Tick(7.6f, 0.f));
	CHECK_FALSE(meter.active);
	CHECK(meter.energy == doctest::Approx(0.f));
	CHECK_FALSE(meter.Tick(1.f, 0.f));

	// Twice as long with OverdriveDuration 1.
	meter.Unlock();
	REQUIRE(meter.Start());
	CHECK_FALSE(meter.Tick(15.f, 1.f));
	CHECK(meter.energy == doctest::Approx(50.f));
	CHECK(meter.End());
	CHECK_FALSE(meter.End());
}

TEST_CASE("the tutorial's unlock opens overdrive with a full meter") {
	OverdriveMeter meter;
	meter.locked = true;
	meter.Unlock();
	CHECK(meter.CanUse());
}
