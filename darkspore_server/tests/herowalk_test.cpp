#include <doctest/doctest.h>

#include "game/aggrolist.h"
#include "game/aitargeting.h"
#include "game/herowalk.h"
#include "game/leveltriggers.h"
#include "game/navigation.h"
#include "game/walktimer.h"
#include "navmesh_builder.h"

#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

using Game::HeroWalkState;
using Game::NavMesh;
using Game::RequestEffect;
using Game::WalkRoute;
using Game::WalkTimer;
using namespace NavMeshBuilder;

namespace {
	// 7 x 7 cells of 2 m with a 3 x 3 block missing from the middle: x and y from 4 to 10 are a wall.
	NavMesh HeroWallMesh() {
		const std::set<std::pair<int, int>> wall = {
			{ 2, 2 }, { 3, 2 }, { 4, 2 }, { 2, 3 }, { 3, 3 }, { 4, 3 }, { 2, 4 }, { 3, 4 }, { 4, 4 } };
		const auto bytes = BuildMesh({ Grid(7, 7, wall) });
		NavMesh mesh;
		REQUIRE(mesh.Parse(bytes.data(), bytes.size()));
		return mesh;
	}

	// A corridor 60 m long and 6 m wide, for walks longer than the 15 m window.
	NavMesh CorridorMesh() {
		const auto bytes = BuildMesh({ Grid(30, 3) });
		NavMesh mesh;
		REQUIRE(mesh.Parse(bytes.data(), bytes.size()));
		return mesh;
	}

	bool InWall(const glm::vec3& point) {
		return point.x > 4.01f && point.x < 9.99f && point.y > 4.01f && point.y < 9.99f;
	}

	float Sideways(const glm::vec3& a, const glm::vec3& b) {
		return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
	}

	// The server's loop for one hero: 50 ms ticks, a plan whenever the state says one is due, the walk
	// moved on at `speed`. Gives the ticks it took to arrive (-1 if it did not within maxTicks).
	int WalkUntilArrived(const NavMesh* mesh, HeroWalkState& state, glm::vec3& at, float speed, int maxTicks, bool& stayedOut,
		int& plans) {
		WalkTimer walk;
		bool windowed = false;
		uint64_t now = 1000;
		stayedOut = true;
		plans = 0;
		for (int tick = 0; tick < maxTicks; ++tick, now += 50) {
			if (state.TakeReplan(now)) {
				auto planned = Game::PlanHeroWalk(mesh, 0.9f, at, state.GetGoal(), 0.f, state.IsWindowed());
				windowed = planned.windowed;
				walk.Start(planned.plan.points);
				++plans;
			}
			walk.Advance(0.05f, speed);
			at = walk.GetPosition();
			stayedOut = stayedOut && !InWall(at);
			if (!walk.IsWalking() && !windowed) {
				state.MarkArrived();
				return tick;
			}
		}
		return -1;
	}
}

TEST_CASE("a hero's point walk plans at once, then every 250 ms, and no more once it arrived") {
	HeroWalkState state;
	CHECK_FALSE(state.IsActive());
	CHECK_FALSE(state.TakeReplan(0));

	state.StartPoint({ 10, 0, 0 }, 1000);
	CHECK(state.GetKind() == HeroWalkState::Kind::Point);
	CHECK(state.TakeReplan(1000));
	CHECK_FALSE(state.TakeReplan(1000));
	CHECK_FALSE(state.TakeReplan(1249));
	CHECK(state.TakeReplan(1250));
	CHECK_FALSE(state.TakeReplan(1300));
	CHECK(state.TakeReplan(1500));

	state.MarkArrived();
	CHECK(state.IsArrived());
	CHECK(state.IsActive());
	CHECK_FALSE(state.TakeReplan(5000));
}

TEST_CASE("a follow plans on every tick") {
	HeroWalkState state;
	state.StartFollow(77, 2.5f, 1000);
	CHECK(state.GetKind() == HeroWalkState::Kind::Follow);
	CHECK(state.GetTargetId() == 77);
	CHECK(state.GetStop() == doctest::Approx(2.5f));
	CHECK_FALSE(state.IsWindowed());
	CHECK(state.TakeReplan(1000));
	CHECK(state.TakeReplan(1050));
	CHECK(state.TakeReplan(1100));
}

TEST_CASE("a new stamp plans a walk under way again at once, and moves an arrived one only when it is short") {
	HeroWalkState state;
	state.StartPoint({ 10, 0, 0 }, 1000);
	CHECK(state.TakeReplan(1000));
	CHECK_FALSE(state.TakeReplan(1100));
	// Under way: at once, whatever the distance.
	state.Rebase(0.f);
	CHECK(state.TakeReplan(1100));
	CHECK_FALSE(state.TakeReplan(1200));
	// The goal is kept.
	CHECK(state.GetGoal() == glm::vec3(10, 0, 0));

	state.MarkArrived();
	state.Rebase(0.4f);
	CHECK(state.IsArrived());
	CHECK_FALSE(state.TakeReplan(2000));
	// Short of where the walk ended: the client is still on its plan, and the walk goes on.
	state.Rebase(0.8f);
	CHECK_FALSE(state.IsArrived());
	CHECK(state.TakeReplan(2000));
	CHECK(state.GetGoal() == glm::vec3(10, 0, 0));

	state.End();
	CHECK_FALSE(state.IsActive());
	CHECK(state.GetKind() == HeroWalkState::Kind::None);
	CHECK_FALSE(state.TakeReplan(3000));
	// Rebase on no walk does nothing.
	state.Rebase(5.f);
	CHECK_FALSE(state.IsActive());
}

TEST_CASE("a player's point goal is clamped to 15 m across the ground; a near one, or an unwindowed walk, is kept") {
	const auto far = Game::WindowGoal({ 0, 0, 0 }, { 40, 0, 2 });
	CHECK(far.x == doctest::Approx(15.f));
	CHECK(far.y == doctest::Approx(0.f));
	CHECK(far.z == doctest::Approx(0.75f));
	CHECK(Game::WindowGoal({ 1, 1, 0 }, { 7, 9, 0 }) == glm::vec3(7, 9, 0));

	// No mesh: the straight line, to the window or the goal.
	const auto windowed = Game::PlanHeroWalk(nullptr, 0.9f, { 0, 0, 0 }, { 40, 0, 0 }, 0.f, true);
	CHECK(windowed.windowed);
	CHECK(windowed.plan.points.back().x == doctest::Approx(15.f));
	const auto whole = Game::PlanHeroWalk(nullptr, 0.9f, { 0, 0, 0 }, { 40, 0, 0 }, 0.f, false);
	CHECK_FALSE(whole.windowed);
	CHECK(whole.plan.points.back().x == doctest::Approx(40.f));
	const auto near = Game::PlanHeroWalk(nullptr, 0.9f, { 0, 0, 0 }, { 10, 0, 0 }, 0.f, true);
	CHECK_FALSE(near.windowed);
	CHECK(near.plan.points.back().x == doctest::Approx(10.f));
}

TEST_CASE("a hero's walk goes around a wall on the mesh, and a 40 m walk arrives through its re-plans") {
	const auto mesh = HeroWallMesh();
	const auto plan = Game::PlanHeroWalk(&mesh, 0.9f, { 1, 7, 0 }, { 13, 7, 0 }, 0.f, true);
	CHECK(plan.plan.route == WalkRoute::Mesh);
	CHECK(plan.plan.points.size() > 2);
	CHECK(NavMesh::PathLength(plan.plan.points) > 14.f);

	HeroWalkState state;
	glm::vec3 at(1, 7, 0);
	state.StartPoint({ 13, 7, 0 }, 1000);
	bool stayedOut = false;
	int plans = 0;
	const int ticks = WalkUntilArrived(&mesh, state, at, 8.25f, 200, stayedOut, plans);
	CHECK(ticks > 0);
	CHECK(stayedOut);
	CHECK(state.IsArrived());
	CHECK(Sideways(at, { 13, 7, 0 }) < 0.01f);

	const auto corridor = CorridorMesh();
	HeroWalkState longWalk;
	glm::vec3 from(1, 3, 0);
	longWalk.StartPoint({ 41, 3, 0 }, 1000);
	const int longTicks = WalkUntilArrived(&corridor, longWalk, from, 8.f, 400, stayedOut, plans);
	CHECK(longTicks > 0);
	CHECK(Sideways(from, { 41, 3, 0 }) < 0.01f);
	// 40 m at 8 m/s is 5 s, in 50 ms ticks; planned again every 250 ms on the way.
	CHECK(longTicks == doctest::Approx(100).epsilon(0.03));
	CHECK(plans >= 15);
}

TEST_CASE("a hero's walk keeps the stamp's height against the mesh") {
	const auto mesh = HeroWallMesh();
	// Stamps are at ground height, about 0.4 below the mesh.
	const auto plan = Game::PlanHeroWalk(&mesh, 0.9f, { 1, 7, -0.4f }, { 13, 7, 0.f }, 0.f, true);
	for (const auto& point : plan.plan.points) {
		CHECK(point.z == doctest::Approx(-0.4f));
	}
}

TEST_CASE("a walk under a slow, a root and its end moves by the speed of each moment") {
	WalkTimer walk;
	walk.Start({ { 0, 0, 0 }, { 30, 0, 0 } });
	float expected = 0;
	auto step = [&](float seconds, float speed) {
		for (int i = 0; i < static_cast<int>(std::round(seconds / 0.05f)); ++i) {
			walk.Advance(0.05f, speed);
			expected += 0.05f * speed;
		}
		CHECK(walk.GetPosition().x == doctest::Approx(expected).epsilon(0.002));
	};
	step(0.5f, 8.25f);
	CHECK(walk.GetPosition().x == doctest::Approx(4.125f).epsilon(0.01));
	// NomadSnipe_SlowDebuff: -0.7, so 30 %.
	step(1.f, 8.25f * 0.3f);
	CHECK(walk.GetPosition().x == doctest::Approx(6.6f).epsilon(0.01));
	// Rooted (Immobilized): no move.
	const auto held = walk.GetPosition();
	step(0.5f, 0.f);
	CHECK(Sideways(walk.GetPosition(), held) < 0.05f);
	CHECK(walk.IsWalking());
	step(0.5f, 8.25f);
	CHECK(walk.GetPosition().x == doctest::Approx(10.725f).epsilon(0.01));
}

TEST_CASE("a stamp beside the walk goes on to the same goal from the stamp") {
	const auto mesh = CorridorMesh();
	HeroWalkState state;
	state.StartPoint({ 17, 3, 0 }, 1000);
	CHECK(state.TakeReplan(1000));
	const glm::vec3 stamp(5, 4, 0);
	state.Rebase(1.f);
	CHECK(state.TakeReplan(1050));
	const auto plan = Game::PlanHeroWalk(&mesh, 0.9f, stamp, state.GetGoal(), 0.f, state.IsWindowed());
	CHECK(plan.plan.points.front() == stamp);
	CHECK(Sideways(plan.plan.points.back(), { 17, 3, 0 }) < 0.01f);
}

TEST_CASE("a request ends the walk, keeps it or (once pursuits are followed) follows, as the client predicts") {
	using Game::ClientRequestResult;
	for (const bool pursuit : { false, true }) {
		// In range: the hero stops unless its ability lets it walk (allowsMovement 1, Always) and does not
		// turn to a point first (faceTargetOnCreate with a point that is not zero, 0xa15610).
		CHECK(Game::DecideRequestEffect(ClientRequestResult::InRange, 0, false, pursuit) == RequestEffect::End);
		CHECK(Game::DecideRequestEffect(ClientRequestResult::InRange, 1, false, pursuit) == RequestEffect::Keep);
		CHECK(Game::DecideRequestEffect(ClientRequestResult::InRange, 1, true, pursuit) == RequestEffect::End);
		CHECK(Game::DecideRequestEffect(ClientRequestResult::InRange, 2, false, pursuit) == RequestEffect::End);
		for (const int allows : { 0, 1, 2 }) {
			for (const bool faces : { false, true }) {
				// A request the client refuses, or finds out of range without shouldPursue: its mover is not touched.
				CHECK(Game::DecideRequestEffect(ClientRequestResult::Refused, allows, faces, pursuit) == RequestEffect::Keep);
				CHECK(Game::DecideRequestEffect(ClientRequestResult::OutOfRange, allows, faces, pursuit) == RequestEffect::Keep);
				// Out of range with shouldPursue: a pursuit, frozen at the stamp until the server follows it.
				CHECK(Game::DecideRequestEffect(ClientRequestResult::Pursue, allows, faces, pursuit) ==
					(pursuit ? RequestEffect::Follow : RequestEffect::End));
			}
		}
	}
	CHECK(std::string(Game::RequestEffectName(RequestEffect::Keep)) == "keep");
}

TEST_CASE("the client's request check refuses first, then tests the range, as 0x4e54d0 orders it") {
	using Game::ClientRequestResult;
	Game::ClientRequestFacts facts;
	CHECK(Game::PredictClientRequest(facts) == ClientRequestResult::Refused);
	facts.known = true;
	CHECK(Game::PredictClientRequest(facts) == ClientRequestResult::InRange);
	facts.inRange = false;
	CHECK(Game::PredictClientRequest(facts) == ClientRequestResult::OutOfRange);
	facts.shouldPursue = true;
	CHECK(Game::PredictClientRequest(facts) == ClientRequestResult::Pursue);
	// A cooldown, no mana or Silence on a non-basic comes before the range: nothing pursues.
	facts.castReady = false;
	CHECK(Game::PredictClientRequest(facts) == ClientRequestResult::Refused);
	facts.castReady = true;
	facts.silencedNonBasic = true;
	CHECK(Game::PredictClientRequest(facts) == ClientRequestResult::Refused);
	CHECK(std::string(Game::ClientRequestResultName(ClientRequestResult::OutOfRange)) == "outofrange");
}

TEST_CASE("the client's range check: footprints for a target object, the hero's alone for the point") {
	Game::ClientRangeFacts facts;
	facts.heroFootprint = 1.f;
	facts.point = { 100, 0, 0 };
	// No range: always in range; a melee ability with none has 2 m.
	CHECK(Game::ClientInRange(facts, { 0, 0, 0 }));
	facts.melee = true;
	CHECK(Game::ClientRange(facts) == doctest::Approx(2.f));
	CHECK_FALSE(Game::ClientInRange(facts, { 0, 0, 0 }));
	CHECK(Game::ClientInRange(facts, { 97.5f, 0, 0 }));
	// A target: within range between the two footprints, 3D.
	facts.hasTarget = true;
	facts.target = { 5, 0, 0 };
	facts.targetFootprint = 1.5f;
	CHECK(Game::ClientInRange(facts, { 0.6f, 0, 0 }));
	CHECK_FALSE(Game::ClientInRange(facts, { 0.4f, 0, 0 }));
	CHECK_FALSE(Game::ClientInRange(facts, { 0.6f, 0, 3 }));
	// A target out of range still passes when the point is in range.
	facts.point = { -2, 0, 0 };
	CHECK(Game::ClientInRange(facts, { 0, 0, 0 }));
	// RangeIncrease only for a basic that is not melee; AoeRadius for an AoE.
	Game::ClientRangeFacts ranged;
	ranged.range = 10.f;
	ranged.basic = true;
	ranged.rangeIncrease = 0.5f;
	CHECK(Game::ClientRange(ranged) == doctest::Approx(15.f));
	ranged.melee = true;
	CHECK(Game::ClientRange(ranged) == doctest::Approx(10.f));
	ranged.aoe = true;
	ranged.aoeRadius = 1.f;
	CHECK(Game::ClientRange(ranged) == doctest::Approx(20.f));
}

TEST_CASE("the client pursues with the bare ranked range, not the in-range test's (0x9dddc0)") {
	// The rank fallback: 0 at a rank above 1 is rank 1's; at rank 1 it stays 0. Melee with none is 2.0.
	CHECK(Game::ClientRankedRange(6.f, 4.f, 3, false) == doctest::Approx(6.f));
	CHECK(Game::ClientRankedRange(0.f, 4.f, 3, false) == doctest::Approx(4.f));
	CHECK(Game::ClientRankedRange(0.f, 4.f, 1, false) == 0.f);
	CHECK(Game::ClientRankedRange(0.f, 0.f, 2, true) == doctest::Approx(2.f));
	CHECK(Game::ClientRankedRange(-1.f, 0.f, 1, true) == doctest::Approx(2.f));
	// RangeIncrease grows the in-range test only; the pursuit stops at the bare range.
	Game::ClientRangeFacts ranged;
	ranged.range = 10.f;
	ranged.basic = true;
	ranged.rangeIncrease = 0.5f;
	CHECK(Game::ClientRange(ranged) == doctest::Approx(15.f));
	CHECK(Game::ClientPursuitRange(ranged) == doctest::Approx(10.f));
	// So does AoeRadius.
	ranged.basic = false;
	ranged.aoe = true;
	ranged.aoeRadius = 1.f;
	CHECK(Game::ClientRange(ranged) == doctest::Approx(20.f));
	CHECK(Game::ClientPursuitRange(ranged) == doctest::Approx(10.f));
	// A melee ability with no range pursues to 2 m, as it tests the range at 2 m.
	Game::ClientRangeFacts melee;
	melee.melee = true;
	melee.basic = true;
	melee.rangeIncrease = 0.5f;
	CHECK(Game::ClientPursuitRange(melee) == doctest::Approx(2.f));
	CHECK(Game::ClientRange(melee) == doctest::Approx(2.f));
	// No range and not melee: no pursuit distance (and always in range).
	CHECK(Game::ClientPursuitRange(Game::ClientRangeFacts {}) == 0.f);
}

TEST_CASE("a pursuit of a ground point stops short of it by its stop distance") {
	HeroWalkState state;
	state.StartPoint({ 30, 0, 0 }, 1000, true, 4.f);
	CHECK(state.GetStop() == doctest::Approx(4.f));
	CHECK(state.IsWindowed());
	state.StartPoint({ 30, 0, 0 }, 1000);
	CHECK(state.GetStop() == 0.f);
}

TEST_CASE("a closed door cuts a hero's walk a footprint short of it") {
	const auto mesh = CorridorMesh();
	// A door across the corridor at x 20, 2 m thick.
	const std::vector<Game::GroundBox> doors { { { 20, 3, 0 }, { 1, 6 }, 0.f } };
	const auto plan = Game::PlanHeroWalk(&mesh, 1.06f, { 5, 3, 0 }, { 18 + 10, 3, 0 }, 0.f, true, doors);
	CHECK(plan.cut);
	CHECK(plan.plan.points.back().x == doctest::Approx(20.f - 1.f - 1.06f).epsilon(0.001));
	const auto open = Game::PlanHeroWalk(&mesh, 1.06f, { 5, 3, 0 }, { 18, 3, 0 }, 0.f, true, {});
	CHECK_FALSE(open.cut);
	CHECK(open.plan.points.back().x == doctest::Approx(18.f));
}

namespace {
	struct HordeHandler : Game::LevelTriggerHandler {
		int events = 0;
		std::optional<bool> CallNative(const std::string&, uint32_t, uint32_t) override {
			return std::nullopt;
		}
		void RaiseEvent(const std::string&, uint32_t, uint32_t) override {
			++events;
		}
		bool CallLua(const std::string&, uint32_t, uint32_t) override {
			return false;
		}
	};
}

TEST_CASE("a walked hero starts 1-1's first horde once, whatever its re-anchors and its way out and back do") {
	// Horde_1's spawnTrigger: a 15 m sphere, the first player in, once only, the "horde triggered" event.
	Game::LevelTriggers triggers;
	Game::LevelTriggerSpec spec;
	spec.area = Game::TriggerArea::Sphere(glm::vec3(0.f), 15.f);
	spec.activation = Game::TriggerVolumeActivationType::FirstPlayerIn;
	spec.onceOnly = true;
	spec.enter = { "", "horde triggered", "" };
	spec.ownerId = 500;
	const auto handle = triggers.Add(spec);
	HordeHandler handler;
	int enters = 0;

	glm::vec3 at(-25, 0, 0);
	auto tick = [&] {
		for (const auto& event : triggers.Update({ { 7, at, 1.06f, 0 } }, 1, 0.05f)) {
			enters += event.enter ? 1 : 0;
			triggers.Fire(event, handler);
		}
	};
	auto walkTo = [&](const glm::vec3& goal, bool stepBackAtEdge) {
		WalkTimer walk;
		walk.Start({ at, goal });
		bool stepped = false;
		for (int i = 0; i < 400 && walk.IsWalking(); ++i) {
			walk.Advance(0.05f, 8.25f);
			at = walk.GetPosition();
			tick();
			// A stamp 0.3 m behind, just after the edge: the hero is put back outside for a tick.
			if (stepBackAtEdge && !stepped && enters > 0) {
				stepped = true;
				at = at - glm::normalize(goal - at) * 0.3f - glm::vec3(1.2f, 0, 0);
				tick();
				walk.Start({ at, goal });
			}
		}
	};
	walkTo({ 0, 0, 0 }, true);
	walkTo({ -30, 0, 0 }, false);
	walkTo({ 0, 0, 0 }, false);
	CHECK(triggers.HasFired(handle));
	CHECK(handler.events == 1);
	CHECK(enters >= 1);
}

TEST_CASE("a pursuit follows its moving target to the stop distance, re-planned every tick and never windowed") {
	HeroWalkState state;
	state.StartFollow(9, 3.f, 1000);
	CHECK_FALSE(state.IsWindowed());
	// 40 m away: the whole way, less the stop.
	const auto far = Game::PlanHeroWalk(nullptr, 1.f, { 0, 0, 0 }, { 40, 0, 0 }, state.GetStop(), state.IsWindowed());
	CHECK_FALSE(far.windowed);
	CHECK(far.plan.points.back().x == doctest::Approx(37.f));

	// The target walks away at 4 m/s (1 m per 250 ms); the hero follows at 8.25.
	glm::vec3 hero(0, 0, 0);
	glm::vec3 target(12, 0, 0);
	WalkTimer walk;
	uint64_t now = 1000;
	int plans = 0;
	for (int tick = 0; tick < 80; ++tick, now += 50) {
		target.x += 4.f * 0.05f;
		if (state.TakeReplan(now)) {
			++plans;
			walk.Start(Game::PlanHeroWalk(nullptr, 1.f, hero, target, state.GetStop(), state.IsWindowed()).plan.points);
		}
		walk.Advance(0.05f, 8.25f);
		hero = walk.GetPosition();
	}
	CHECK(plans == 80);
	const float gap = Sideways(hero, target);
	CHECK(gap >= 3.f - 0.05f);
	CHECK(gap <= 3.f + 0.45f);
}

TEST_CASE("a hop that lands before the next plan was due plans again at once; an arrived walk stays arrived") {
	HeroWalkState state;
	state.StartPoint({ 12, 0, 0 }, 1000);
	CHECK(state.TakeReplan(1000));
	// A knockback from 1020 ms to 1080 ms ended the tracked walk: the next plan was due only at 1250.
	CHECK_FALSE(state.TakeReplan(1080));
	state.ReplanNow();
	CHECK(state.TakeReplan(1080));
	CHECK_FALSE(state.TakeReplan(1100));
	CHECK(state.TakeReplan(1330));

	state.MarkArrived();
	state.ReplanNow();
	CHECK_FALSE(state.TakeReplan(2000));
	HeroWalkState none;
	none.ReplanNow();
	CHECK_FALSE(none.TakeReplan(0));
}

TEST_CASE("a walked hero touches an NPC's aggro circle when it gets there, and a re-anchor back over the edge changes nothing latched") {
	// A 20 m perception circle at the origin; the hero, 0.5 m footprint, walks in from 30 m at 6 m/s.
	// Its client sends a stamp only every second; frozen on the stamps, the server saw it up to 6 m late.
	const glm::vec3 npc(0, 0, 0);
	WalkTimer walk;
	walk.Start({ { -30, 0, 0 }, { -5, 0, 0 } });
	float firstTouch = -1;
	float firstFrozenTouch = -1;
	glm::vec3 stamp(-30, 0, 0);
	for (int tick = 1; tick <= 100; ++tick) {
		walk.Advance(0.05f, 6.f);
		const float now = tick * 0.05f;
		if (tick % 20 == 0) {
			stamp = walk.GetPosition();
		}
		if (firstTouch < 0 && Game::TouchesCircle(npc, 20.f, walk.GetPosition(), 0.5f)) {
			firstTouch = now;
		}
		if (firstFrozenTouch < 0 && Game::TouchesCircle(npc, 20.f, stamp, 0.5f)) {
			firstFrozenTouch = now;
		}
	}
	// (30 - 20.5) / 6 = 1.58 s.
	CHECK(firstTouch == doctest::Approx(1.6f).epsilon(0.04));
	CHECK(firstFrozenTouch == doctest::Approx(2.f));

	// The aggro trigger takes the hero once; a stamp 0.3 m back across the edge right after does not
	// make it a second entrant: the list already holds it.
	Game::AggroList list;
	list.Add(7, 1.f, 0, 0.f, 0.f, 1600, -1.f);
	CHECK(list.Contains(7));
	CHECK_FALSE(Game::TouchesCircle(npc, 20.f, { -20.8f, 0, 0 }, 0.5f));
	list.Add(7, 1.f, 0, 0.f, 0.f, 1650, -1.f);
	CHECK(list.GetIds().size() == 1);
}

TEST_CASE("a dwell trigger walked into fires once after its time; a re-anchor inside keeps the timer, one back over the edge starts it again") {
	// A 5 m sphere with a 2 s dwell (as the boss and tutorial dwell triggers), first player in.
	auto make = [] {
		Game::LevelTriggerSpec spec;
		spec.area = Game::TriggerArea::Sphere(glm::vec3(0.f), 5.f);
		spec.activation = Game::TriggerVolumeActivationType::FirstPlayerIn;
		spec.dwellSeconds = 2.f;
		spec.ownerId = 500;
		return spec;
	};
	auto run = [&](float stepBack) {
		Game::LevelTriggers triggers;
		triggers.Add(make());
		WalkTimer walk;
		walk.Start({ { -12, 0, 0 }, { -3, 0, 0 } });
		int enters = 0;
		float enteredAt = -1;
		bool stepped = false;
		for (int tick = 1; tick <= 160; ++tick) {
			walk.Advance(0.05f, 6.f);
			glm::vec3 at = walk.GetPosition();
			// Just inside the edge, a stamp puts the hero back by stepBack, and the walk goes on from there.
			if (!stepped && at.x > -5.f + 0.6f) {
				stepped = true;
				at.x -= stepBack;
				walk.Start({ at, { -3, 0, 0 } });
			}
			for (const auto& event : triggers.Update({ { 7, at, 0.5f, 0 } }, 1, 0.05f)) {
				if (event.enter) {
					++enters;
					enteredAt = enteredAt < 0 ? tick * 0.05f : enteredAt;
				}
			}
		}
		return std::pair { enters, enteredAt };
	};
	// The hero's body touches the sphere at x = -5.5, 1.08 s in; the dwell is up 2 s later.
	const auto [inside, insideAt] = run(0.3f);
	CHECK(inside == 1);
	CHECK(insideAt == doctest::Approx(3.1f).epsilon(0.03));
	// INFERRED, no hysteresis: back over the edge restarts the 2 s, as a stamp did on a frozen hero.
	const auto [back, backAt] = run(1.5f);
	CHECK(back == 1);
	CHECK(backAt > insideAt + 0.1f);
}

TEST_CASE("a server walk on a hero follows a target without 0x100 and windows a point goal with no target (0x9e8700)") {
	CHECK(Game::ServerMoveFollows(9, 0x001));
	CHECK_FALSE(Game::ServerMoveFollows(9, 0x101));
	CHECK_FALSE(Game::ServerMoveFollows(0, 0x001));
	CHECK(Game::ServerMoveWindowed(0));
	CHECK_FALSE(Game::ServerMoveWindowed(9));

	Game::ServerMoveTrack follow;
	follow.follow = true;
	follow.targetId = 9;
	follow.goal = { 10, 0, 0 };
	follow.nextMs = 1250;
	// Not due yet: kept, whatever the target did; gone: stopped at once.
	CHECK(follow.Step(1200, glm::vec3(14, 0, 0)) == Game::ServerMoveStep::Keep);
	CHECK(follow.Step(1200, std::nullopt) == Game::ServerMoveStep::Stop);
	// Due: planned again once the target moved half a metre from the goal, and the next wait starts.
	CHECK(follow.Step(1250, glm::vec3(10.3f, 0, 0)) == Game::ServerMoveStep::Keep);
	CHECK(follow.nextMs == 1500);
	CHECK(follow.Step(1500, glm::vec3(10.6f, 0, 0)) == Game::ServerMoveStep::Replan);
	CHECK(follow.nextMs == 1750);

	Game::ServerMoveTrack point;
	point.goal = { 40, 0, 0 };
	point.windowed = true;
	point.nextMs = 1250;
	CHECK(point.Step(1250, std::nullopt) == Game::ServerMoveStep::Replan);
	point.windowed = false;
	CHECK(point.Step(1500, std::nullopt) == Game::ServerMoveStep::Keep);
}

TEST_CASE("a charge re-planned after its target ends at the stop distance from where the target went; planned once, it ends where the target stood") {
	const auto run = [](bool replan) {
		glm::vec3 hero(0, 0, 0);
		glm::vec3 target(10, 0, 0);
		const float stop = 2.f;
		Game::ServerMoveTrack track;
		track.follow = true;
		track.targetId = 9;
		track.goal = target;
		track.stop = stop;
		uint64_t now = 1000;
		track.nextMs = now + Game::heroReplanMs;
		WalkTimer walk;
		walk.Start(Game::PlanHeroWalk(nullptr, 1.f, hero, target, stop, false).plan.points);
		int replans = 0;
		for (int tick = 0; tick < 60; ++tick, now += 50) {
			// The target steps sideways at 4 m/s for the first second.
			if (tick < 20) {
				target.y += 4.f * 0.05f;
			}
			if (replan && track.Step(now, target) == Game::ServerMoveStep::Replan) {
				++replans;
				track.goal = target;
				walk.Start(Game::PlanHeroWalk(nullptr, 1.f, hero, target, stop, false).plan.points);
			}
			walk.Advance(0.05f, 12.f);
			hero = walk.GetPosition();
		}
		return std::pair { Sideways(hero, target), replans };
	};
	const auto [gap, replans] = run(true);
	CHECK(replans >= 3);
	CHECK(gap == doctest::Approx(2.f).epsilon(0.05));
	const auto [onceGap, none] = run(false);
	CHECK(none == 0);
	CHECK(onceGap > 3.f);
}

TEST_CASE("a 40 m server point walk is windowed to 15 m and arrives through its re-plans") {
	glm::vec3 hero(0, 0, 0);
	const glm::vec3 goal(40, 0, 0);
	Game::ServerMoveTrack track;
	track.goal = goal;
	uint64_t now = 1000;
	auto plan = Game::PlanHeroWalk(nullptr, 1.f, hero, goal, 0.f, Game::ServerMoveWindowed(0));
	CHECK(plan.windowed);
	CHECK(plan.plan.points.back().x == doctest::Approx(15.f));
	track.windowed = plan.windowed;
	track.nextMs = now + Game::heroReplanMs;
	WalkTimer walk;
	walk.Start(plan.plan.points);
	for (int tick = 0; tick < 120 && walk.IsWalking(); ++tick, now += 50) {
		if (track.Step(now, std::nullopt) == Game::ServerMoveStep::Replan) {
			plan = Game::PlanHeroWalk(nullptr, 1.f, hero, goal, 0.f, true);
			track.windowed = plan.windowed;
			walk.Start(plan.plan.points);
		}
		walk.Advance(0.05f, 8.25f);
		hero = walk.GetPosition();
	}
	CHECK_FALSE(track.windowed);
	CHECK(Sideways(hero, goal) < 0.05f);
}
