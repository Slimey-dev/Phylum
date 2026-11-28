#include <doctest/doctest.h>

#include "game/walksends.h"

using Game::MoveCommand;
using Game::WalkSends;

namespace {
	MoveCommand Walk(uint32_t target = 0, float stop = 0.f) {
		return { .flags = 0x001, .targetId = target, .stopDistance = stop };
	}

	MoveCommand TurnTo(const glm::vec3& facing, const glm::vec3& point) {
		return { .flags = 0x042, .facing = facing, .targetPosition = point };
	}
}

TEST_CASE("walk flags are moves and follows, not pushes or stops") {
	CHECK(Game::IsWalkFlags(0x001));
	CHECK(Game::IsWalkFlags(0x101));
	CHECK(Game::IsWalkFlags(0x400));
	CHECK(Game::IsWalkFlags(0x801));
	CHECK_FALSE(Game::IsWalkFlags(0x042));
	CHECK_FALSE(Game::IsWalkFlags(0x102));
	CHECK_FALSE(Game::IsWalkFlags(0x008));
	CHECK_FALSE(Game::IsWalkFlags(0x020));
	CHECK_FALSE(Game::IsWalkFlags(0x021));
}

TEST_CASE("a walk gets one whole command, then none while it goes on") {
	WalkSends sends;
	CHECK(sends.NeedsCommand(Walk(), false));
	sends.CommandSent(Walk(), 0);
	CHECK(sends.IsWalkCommand());
	// Redirected while under way (a pursuit's resend): the partial goal is enough.
	CHECK_FALSE(sends.NeedsCommand(Walk(), true));
	// A new walk after the last one ended starts with a command again.
	CHECK(sends.NeedsCommand(Walk(), false));
}

TEST_CASE("a walk of another kind gets a whole command") {
	WalkSends sends;
	sends.CommandSent(Walk(), 0);
	CHECK(sends.NeedsCommand(Walk(9), true));
	CHECK(sends.NeedsCommand(Walk(0, 2.f), true));
	CHECK(sends.NeedsCommand({ .flags = 0x101 }, true));
	// After a stop the clients hold the creature: the next walk is a new one.
	sends.CommandSent({ .flags = 0x020 }, 100);
	CHECK_FALSE(sends.IsWalkCommand());
	CHECK(sends.NeedsCommand(Walk(), true));
}

TEST_CASE("the partial goal goes again after three quarters of a unit and 250 ms") {
	// A walker at 4 units a second: its point is 3 units ahead of it.
	WalkSends sends;
	CHECK(sends.ShouldSendPartial({ 3, 0, 0 }, { 0, 0, 0 }, false, 0));
	sends.PartialSent({ 3, 0, 0 }, 0);
	// Moved enough, too soon.
	CHECK_FALSE(sends.ShouldSendPartial({ 4, 0, 0 }, { 1, 0, 0 }, false, 200));
	// Soon enough, not moved enough.
	CHECK_FALSE(sends.ShouldSendPartial({ 3.5f, 0, 0 }, { 0.5f, 0, 0 }, false, 400));
	CHECK(sends.ShouldSendPartial({ 3.75f, 0, 0 }, { 0.75f, 0, 0 }, false, 250));
}

TEST_CASE("a slow walker's partial goal goes again before its client catches up with it") {
	// At 0.4 units a second the point is 0.3 ahead, and it would take the point 1.9 s to move 0.75.
	WalkSends sends;
	sends.PartialSent({ 0.3f, 0, 0 }, 0);
	// 0.1 walked: still well short of the last point.
	CHECK_FALSE(sends.ShouldSendPartial({ 0.4f, 0, 0 }, { 0.1f, 0, 0 }, false, 250));
	// 0.2 walked: within half the lookahead of it.
	CHECK(sends.ShouldSendPartial({ 0.5f, 0, 0 }, { 0.2f, 0, 0 }, false, 500));
}

TEST_CASE("the end of a walk goes out even when it is close to the last partial goal") {
	WalkSends sends;
	sends.PartialSent({ 9.6f, 0, 0 }, 0);
	CHECK_FALSE(sends.ShouldSendPartial({ 10, 0, 0 }, { 7, 0, 0 }, false, 300));
	CHECK(sends.ShouldSendPartial({ 10, 0, 0 }, { 7, 0, 0 }, true, 300));
	// Still no sooner than 250 ms after the last one.
	CHECK_FALSE(sends.ShouldSendPartial({ 10, 0, 0 }, { 7, 0, 0 }, true, 100));
	sends.PartialSent({ 10, 0, 0 }, 300);
	CHECK_FALSE(sends.ShouldSendPartial({ 10, 0, 0 }, { 8, 0, 0 }, true, 600));
	CHECK_FALSE(sends.PartialDiffers({ 10, 0, 0 }));
	CHECK(sends.PartialDiffers({ 9, 0, 0 }));
}

TEST_CASE("with nothing sent yet the partial goal is somewhere else") {
	WalkSends sends;
	CHECK(sends.PartialDiffers({ 0, 0, 0 }));
	CHECK_FALSE(sends.GetLastPartial());
}

TEST_CASE("a turn is sent, but the same turn again is not") {
	WalkSends sends;
	const auto turn = TurnTo({ 1, 0, 0 }, { 10, 0, 0 });
	CHECK(sends.CheckTurn(turn, true, 0) == WalkSends::Turn::Send);
	sends.CommandSent(turn, 0);
	CHECK(sends.CheckTurn(turn, true, 1000) == WalkSends::Turn::Repeat);
	CHECK(sends.CheckTurn(turn, false, 1000) == WalkSends::Turn::Repeat);
}

TEST_CASE("an asked-for turn goes at once; one the update found waits and needs a real turn") {
	WalkSends sends;
	sends.CommandSent(TurnTo({ 1, 0, 0 }, { 10, 0, 0 }), 0);

	// A little turn, from facing a hero that moved: asked for (a cast) it goes, found it does not.
	const auto little = TurnTo({ 1, 0.05f, 0 }, { 10, 0.5f, 0 });
	CHECK(sends.CheckTurn(little, true, 50) == WalkSends::Turn::Send);
	CHECK(sends.CheckTurn(little, false, 500) == WalkSends::Turn::Repeat);

	// A real turn the update found waits out 250 ms after the last command.
	const auto real = TurnTo({ 0, 1, 0 }, { 0, 10, 0 });
	CHECK(sends.CheckTurn(real, false, 100) == WalkSends::Turn::Later);
	CHECK(sends.CheckTurn(real, false, 250) == WalkSends::Turn::Send);
}

TEST_CASE("a turn after a walk is another kind and goes at once") {
	WalkSends sends;
	sends.CommandSent(Walk(), 0);
	CHECK(sends.CheckTurn(TurnTo({ 0, 1, 0 }, { 0, 5, 0 }), false, 10) == WalkSends::Turn::Send);
	CHECK(sends.CheckTurn({ .flags = 0x102, .targetId = 3 }, false, 10) == WalkSends::Turn::Send);
}
