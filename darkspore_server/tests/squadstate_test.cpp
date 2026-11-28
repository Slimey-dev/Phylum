// Include
#include "game/squadstate.h"

#include <doctest/doctest.h>

using namespace Game;

namespace {
	// Three living heroes, the first one deployed.
	SquadState FullSquad() {
		SquadState squad;
		squad.squadSize = 3;
		for (auto& hero : squad.heroes) {
			hero.present = true;
			hero.health = 200.f;
		}
		squad.deployedSlot = 0;
		squad.deployedExists = true;
		squad.deployedHealth = 200.f;
		return squad;
	}
}

TEST_CASE("living heroes count the deployed one by its object and the others by their record") {
	auto squad = FullSquad();
	CHECK(squad.LivingHeroes() == 3);

	// The record of the deployed slot is not what counts.
	squad.heroes[0].health = 0.f;
	CHECK(squad.LivingHeroes() == 3);
	squad.deployedHealth = 0.f;
	CHECK(squad.LivingHeroes() == 2);
	CHECK(squad.DeployedIsDead());

	squad.heroes[1].health = 0.f;
	squad.heroes[2].health = -5.f;
	CHECK(squad.LivingHeroes() == 0);

	// A deployed slot with no object is not alive (0x9c23f0).
	auto gone = FullSquad();
	gone.deployedExists = false;
	CHECK(gone.LivingHeroes() == 2);
}

TEST_CASE("a swap to a living reserve hero is allowed") {
	const auto squad = FullSquad();
	CHECK(squad.Admit(1, 0) == SwapAnswer::Allowed);
	CHECK(squad.Admit(2, 0) == SwapAnswer::Allowed);
}

TEST_CASE("a swap does not need the deployed hero alive") {
	auto squad = FullSquad();
	squad.deployedHealth = 0.f;
	CHECK(squad.Admit(1, 0) == SwapAnswer::Allowed);
}

TEST_CASE("past the squad's size is answer 4") {
	auto squad = FullSquad();
	squad.squadSize = 2;
	CHECK(squad.Admit(2, 0) == SwapAnswer::NotInSquad);
	CHECK(squad.Admit(7, 0) == SwapAnswer::NotInSquad);
}

TEST_CASE("a dead hero, or a slot past three, is answer 3") {
	auto squad = FullSquad();
	squad.heroes[2].health = 0.f;
	CHECK(squad.Admit(2, 0) == SwapAnswer::Perished);

	// The deployed slot itself, when its hero is dead.
	squad.deployedHealth = 0.f;
	CHECK(squad.Admit(0, 0) == SwapAnswer::Perished);

	squad.squadSize = 5;
	CHECK(squad.Admit(3, 0) == SwapAnswer::Perished);
}

TEST_CASE("SwapDisabled on the deployed hero is answer 2, before Silence") {
	auto squad = FullSquad();
	squad.deployedSwapDisabled = true;
	squad.deployedSilenced = true;
	CHECK(squad.Admit(1, 0) == SwapAnswer::SwapDisabled);
}

TEST_CASE("Silence on the deployed hero is answer 5") {
	auto squad = FullSquad();
	squad.deployedSilenced = true;
	CHECK(squad.Admit(1, 0) == SwapAnswer::Silenced);
}

TEST_CASE("a deploy deadline still ahead is answer 1") {
	auto squad = FullSquad();
	squad.heroes[1].deployDeadlineMs = 5'000;
	CHECK(squad.Admit(1, 4'999) == SwapAnswer::Cooldown);
	CHECK(squad.Admit(1, 5'000) == SwapAnswer::Allowed);
}

TEST_CASE("the deployed slot, or a slot with no hero, is answer 6") {
	auto squad = FullSquad();
	CHECK(squad.Admit(0, 0) == SwapAnswer::Unavailable);

	squad.heroes[2].present = false;
	CHECK(squad.Admit(2, 0) == SwapAnswer::Unavailable);
}

TEST_CASE("the first living reserve and the first dead hero") {
	auto squad = FullSquad();
	CHECK(squad.FirstLivingReserve() == 1);
	CHECK(squad.FirstDeadHero() == SquadState::slots);

	squad.deployedHealth = 0.f;
	squad.heroes[1].health = 0.f;
	CHECK(squad.FirstLivingReserve() == 2);
	// Slot order, the deployed one first (0x9c3270 stops at the first).
	CHECK(squad.FirstDeadHero() == 0);

	squad.heroes[2].health = 0.f;
	CHECK(squad.FirstLivingReserve() == SquadState::slots);
}
