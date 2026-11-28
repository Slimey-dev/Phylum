// Include
#include "game/engineconditions.h"
#include "game/levelend.h"
#include "utils/functions.h"

#include <doctest/doctest.h>

using namespace Game;

TEST_CASE("the boss's death marks the director's boss complete, once") {
	BossState boss;
	CHECK_FALSE(boss.IsBossDead());
	// No boss yet: no death is the boss's.
	CHECK_FALSE(boss.OnDeath(0));
	CHECK_FALSE(boss.OnDeath(17));

	boss.SetBossId(17);
	CHECK_FALSE(boss.OnDeath(16));
	CHECK_FALSE(boss.IsBossDead());
	CHECK(boss.OnDeath(17));
	CHECK(boss.IsBossDead());
	// Told once.
	CHECK_FALSE(boss.OnDeath(17));
	CHECK_FALSE(boss.MarkBossDead());
}

TEST_CASE("a hook can mark the boss dead without a boss object") {
	BossState boss;
	CHECK(boss.MarkBossDead());
	CHECK(boss.IsBossDead());
}

TEST_CASE("with EXIT_CIRCLE, BossDead is the engine's and holds once the boss is dead; removed, the script answers") {
	// The condition LevelExitPoint.Phase names; also the UI variable the client sets from the flag.
	CHECK(utils::hash_id("BossDead") == 0x3f09b40c);

	BossState boss;
	EngineConditions conditions;
	conditions.Set(utils::hash_id("BossDead"), [&boss](uint32_t) { return boss.IsBossDead(); });

	CHECK(conditions.Contains(0x3f09b40c));
	REQUIRE(conditions.Evaluate(0x3f09b40c, 1).has_value());
	CHECK_FALSE(*conditions.Evaluate(0x3f09b40c, 1));
	boss.MarkBossDead();
	CHECK(*conditions.Evaluate(0x3f09b40c, 1));

	// Any other condition is left to its script.
	CHECK_FALSE(conditions.Evaluate(utils::hash_id("Closest"), 1).has_value());

	// EXIT_CIRCLE off (the default): the shipped Condition_BossDead.lua answers again.
	conditions.Erase(0x3f09b40c);
	CHECK_FALSE(conditions.Contains(0x3f09b40c));
	CHECK_FALSE(conditions.Evaluate(0x3f09b40c, 1).has_value());
}

TEST_CASE("the level completes once, and a completed level cannot fail") {
	LevelEnd end;
	CHECK(end.GetOutcome() == LevelOutcome::Playing);
	CHECK(end.Complete());
	CHECK_FALSE(end.Complete());
	CHECK(end.GetOutcome() == LevelOutcome::Completed);
	CHECK(end.IsOver());

	CHECK_FALSE(end.UpdateSquads(false, 0));
	CHECK_FALSE(end.UpdateSquads(false, 100'000));
	CHECK(end.GetOutcome() == LevelOutcome::Completed);
}

TEST_CASE("a squad wipe fails the level after the wait") {
	LevelEnd end;
	CHECK_FALSE(end.UpdateSquads(true, 1'000));
	CHECK_FALSE(end.UpdateSquads(false, 2'000));
	CHECK_FALSE(end.UpdateSquads(false, 2'000 + LevelEnd::wipeDelayMs - 1));
	CHECK(end.UpdateSquads(false, 2'000 + LevelEnd::wipeDelayMs));
	CHECK(end.GetOutcome() == LevelOutcome::Failed);
	// Failed once; it cannot complete after.
	CHECK_FALSE(end.UpdateSquads(false, 10'000));
	CHECK_FALSE(end.Complete());
}

TEST_CASE("a hero brought back during the wait calls the failure off") {
	LevelEnd end;
	CHECK_FALSE(end.UpdateSquads(false, 0));
	CHECK_FALSE(end.UpdateSquads(true, 1'000));
	// The wait starts again with the next wipe.
	CHECK_FALSE(end.UpdateSquads(false, 2'000));
	CHECK_FALSE(end.UpdateSquads(false, 2'000 + LevelEnd::wipeDelayMs - 1));
	CHECK(end.GetOutcome() == LevelOutcome::Playing);
	CHECK(end.UpdateSquads(false, 2'000 + LevelEnd::wipeDelayMs));
}

TEST_CASE("RETURN TO SHIP beams a living hero out once, after the boss, then completes 1 s later") {
	ReturnToShip button;
	// The client offers it only after the boss; a click before, after the end, or with no living hero
	// beams nothing out.
	CHECK_FALSE(button.Request(0, false, true, true));
	CHECK_FALSE(button.Request(0, true, false, true));
	CHECK_FALSE(button.IsPending(0));
	CHECK_FALSE(button.Request(0, true, true, false));
	CHECK_FALSE(button.HasBeamedOut(0));
	CHECK_FALSE(button.AnyBeamedOut());

	CHECK(button.Request(0, true, true, true));
	CHECK(button.HasBeamedOut(0));
	CHECK_FALSE(button.Request(0, true, true, true));

	// Another player's hero still out there: no LevelComplete yet.
	button.Update(ReturnToShip::Bit(1), 5'000);
	CHECK_FALSE(button.TakeComplete(100'000));

	CHECK(button.Request(1, true, true, true));
	// Both beamed out; an undeployed hero no longer counts as out there.
	button.Update(0, 10'000);
	CHECK_FALSE(button.TakeComplete(10'000 + ReturnToShip::completeDelayMs - 1));
	CHECK(button.TakeComplete(10'000 + ReturnToShip::completeDelayMs));
	CHECK_FALSE(button.TakeComplete(20'000));
}

TEST_CASE("a RETURN TO SHIP click with no living hero is kept until one is deployed") {
	ReturnToShip button;
	// Before the boss or after the end it is not kept: the client does not offer it then.
	CHECK_FALSE(button.Request(0, false, true, false));
	CHECK_FALSE(button.IsPending(0));
	CHECK_FALSE(button.Request(0, true, false, false));
	CHECK_FALSE(button.IsPending(0));

	// The hero is dead when the player clicks: kept, nothing beamed out yet.
	CHECK_FALSE(button.Request(0, true, true, false));
	CHECK(button.IsPending(0));
	CHECK_FALSE(button.HasBeamedOut(0));
	CHECK_FALSE(button.TakeComplete(100'000));

	// A living hero swapped in: the kept click beams it out.
	CHECK(button.Request(0, true, true, true));
	CHECK_FALSE(button.IsPending(0));
	CHECK(button.HasBeamedOut(0));
	button.Update(0, 1'000);
	CHECK(button.TakeComplete(1'000 + ReturnToShip::completeDelayMs));
}

TEST_CASE("the level completes once no player still out there has a living hero") {
	ReturnToShip button;
	// Nobody beamed out yet: nothing is due, even with no living hero anywhere.
	button.Update(0, 500);
	CHECK_FALSE(button.TakeComplete(100'000));

	CHECK(button.Request(0, true, true, true));
	CHECK(button.AnyBeamedOut());
	// Player 1's hero still lives: the level waits. Player 0's own bit does not hold it.
	button.Update(ReturnToShip::Bit(0) | ReturnToShip::Bit(1), 1'000);
	CHECK_FALSE(button.TakeComplete(50'000));
	// A later update: player 1's hero died (or player 1 left), so LevelComplete is due.
	button.Update(ReturnToShip::Bit(0), 60'000);
	CHECK_FALSE(button.TakeComplete(60'000 + ReturnToShip::completeDelayMs - 1));
	CHECK(button.TakeComplete(60'000 + ReturnToShip::completeDelayMs));
	// Due once, whatever later updates say.
	button.Update(0, 70'000);
	CHECK_FALSE(button.TakeComplete(100'000));
}
