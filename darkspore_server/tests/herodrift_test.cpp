#include <doctest/doctest.h>

#include "game/herodrift.h"

#include <string>

using Game::DriftFlag;
using Game::DriftInput;
using Game::DriftSummary;

TEST_CASE("drift is measured across the ground; the height difference is reported apart") {
	DriftInput input;
	input.tracked = { 10, 5, 0.4f };
	input.stamp = { 10, 5, 0 };
	auto result = Game::JudgeStamp(input);
	CHECK(result.drift == doctest::Approx(0.f));
	CHECK(result.dz == doctest::Approx(-0.4f));
	CHECK(result.flag == DriftFlag::Ok);

	input.stamp = { 13, 9, 0.4f };
	result = Game::JudgeStamp(input);
	CHECK(result.drift == doctest::Approx(5.f));
	CHECK(result.dz == doctest::Approx(0.f));
}

TEST_CASE("a stamp further from the last one than the hero can walk is too fast, unless a server move excuses it") {
	DriftInput input;
	input.hasAnchor = true;
	input.previousAnchor = { 0, 0, 0 };
	input.dtMs = 300;
	input.maxSpeed = 8.25f;
	input.stamp = { 3, 0, 0 };
	input.tracked = input.stamp;
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::Ok);
	// 1.25 * 8.25 * 0.3 + 1.5 = 4.59
	input.stamp = { 4.5f, 0, 0 };
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::Ok);
	input.stamp = { 8, 0, 0 };
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::TooFast);
	input.excused = true;
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::Excused);
	// No anchor yet (a hero's first command): nothing to compare.
	input.excused = false;
	input.hasAnchor = false;
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::Ok);
}

TEST_CASE("a stamp off the hero's mesh layer is flagged; one beside it, or no mesh, is not") {
	DriftInput input;
	input.offMesh = 1.2f;
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::OffMesh);
	input.offMesh = 0.16f;
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::Ok);
	input.offMesh = -1.f;
	CHECK(Game::JudgeStamp(input).flag == DriftFlag::Ok);
	CHECK(std::string(Game::DriftFlagName(DriftFlag::TooFast)) == "fast");
	CHECK(std::string(Game::DriftFlagName(DriftFlag::OffMesh)) == "offmesh");
}

TEST_CASE("the drift summary gives each hero's median, p90, max and counts once a minute, then starts again") {
	DriftSummary summary;
	CHECK_FALSE(summary.Due(1000));
	for (int i = 1; i <= 10; ++i) {
		Game::DriftResult result;
		result.drift = static_cast<float>(i) * 0.5f;
		summary.Add(7, result);
	}
	summary.Add(7, { 9.f, 0.f, DriftFlag::TooFast });
	summary.Add(7, { 1.f, 0.f, DriftFlag::OffMesh });
	summary.Add(7, { 30.f, 0.f, DriftFlag::Excused });
	summary.Add(3, { 0.25f, 0.f, DriftFlag::Ok });
	CHECK_FALSE(summary.Due(60999));
	CHECK(summary.Due(61000));

	const auto lines = summary.TakeLines();
	REQUIRE(lines.size() == 2);
	CHECK(lines[0] == "object=3 n=1 median=0.25 p90=0.25 max=0.25 over3=0 fast=0 offmesh=0 excused=0");
	// 0.5 .. 5.0, 9 and 1 (the excused one is left out): 12 values.
	CHECK(lines[1] == "object=7 n=12 median=2.50 p90=5.00 max=9.00 over3=5 fast=1 offmesh=1 excused=1");
	CHECK(summary.TakeLines().empty());
	CHECK_FALSE(summary.Due(61000 + 59999));
	CHECK(summary.Due(121000));
}

TEST_CASE("only a stamp flagged too fast or off the mesh is refused, and only with HERO_POSITION_ENFORCE on") {
	for (const auto flag : { DriftFlag::TooFast, DriftFlag::OffMesh }) {
		CHECK(Game::ShouldRefuse(flag, true));
		CHECK_FALSE(Game::ShouldRefuse(flag, false));
	}
	for (const auto flag : { DriftFlag::Ok, DriftFlag::Excused }) {
		CHECK_FALSE(Game::ShouldRefuse(flag, true));
		CHECK_FALSE(Game::ShouldRefuse(flag, false));
	}
}
