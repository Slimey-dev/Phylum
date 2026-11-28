#include <doctest/doctest.h>

#include "game/deathrules.h"

using namespace Game;

TEST_CASE("a dead agent's cast ends when it needs its agent and does not finish on death") {
	CHECK(EndsWithAgentDeath(true, false));
	CHECK_FALSE(EndsWithAgentDeath(true, true));
	// One that does not need its agent runs on in the client too (0x9e1540 -> 0x9e0ae0).
	CHECK_FALSE(EndsWithAgentDeath(false, false));
	CHECK_FALSE(EndsWithAgentDeath(false, true));
}

TEST_CASE("a corpse refuses only modifiers that would end with its death") {
	CHECK(CorpseRefusesModifier(true, false));
	// A knockback or resurrect modifier finishes on death.
	CHECK_FALSE(CorpseRefusesModifier(true, true));
	// BeingRepaired is OnAgentDestroyed: a repair works on a corpse.
	CHECK_FALSE(CorpseRefusesModifier(false, false));
}

TEST_CASE("a scripted corpse's fallback comes after the death behavior's wait and fade") {
	// No timer set yet: the behavior's own 10 s, then 5 s of fade, then the margin.
	CHECK(ScriptedCorpseDeadline(1000, 0) == 1000 + 10000 + 5000 + 1000);
	// A repair set the timer again later: the fallback follows it.
	CHECK(ScriptedCorpseDeadline(1000, 30000) == 30000 + 5000 + 1000);
	// A timer that ends before the behavior's own wait does not shorten it.
	CHECK(ScriptedCorpseDeadline(1000, 2000) == 1000 + 10000 + 5000 + 1000);
}

TEST_CASE("a revived enemy gives its kill back, so a second kill counts once") {
	KillCredit credit;
	credit.OnKill(299, 0);
	const auto back = credit.OnRevived(299);
	REQUIRE(back.has_value());
	CHECK(*back == 0);
	// Revived again without a counted kill in between: nothing to give back.
	CHECK_FALSE(credit.OnRevived(299).has_value());

	credit.OnKill(299, 1);
	CHECK(credit.OnRevived(299) == std::optional<uint8_t>(1));
	// One never counted for a player.
	CHECK_FALSE(credit.OnRevived(300).has_value());
}

TEST_CASE("a forgotten id holds no kill, so a recycled id gives nothing back") {
	KillCredit credit;
	credit.OnKill(299, 0);
	// The body went (or the id died again by no player's hand), and a new object took the id.
	credit.Forget(299);
	CHECK_FALSE(credit.OnRevived(299).has_value());
	// Forgetting an id never credited is harmless.
	credit.Forget(300);
	CHECK_FALSE(credit.OnRevived(300).has_value());
}
