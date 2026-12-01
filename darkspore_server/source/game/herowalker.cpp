// Include
#include "herowalker.h"

#include "config.h"
#include "heropositioncheck.h"
#include "instance.h"
#include "levelencounters.h"
#include "locomotion.h"
#include "lua.h"
#include "navmesh.h"
#include "object.h"
#include "objectmanager.h"

#include "utils/functions.h"
#include "walksends.h"
#include "walktimer.h"

#include <format>
#include <vector>

// Game
namespace Game {
	namespace {
		float Sideways(const glm::vec3& a, const glm::vec3& b) {
			return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
		}
	}

	HeroWalker::HeroWalker(Instance& game) : mGame(game) {}

	bool HeroWalker::Enabled() {
		return Config::GetBool(CONFIG_HERO_WALK);
	}

	void HeroWalker::Rebase(const ObjectPtr& object, const glm::vec3& stamp) {
		if (!object) {
			return;
		}
		const auto& locomotion = object->GetLocomotionData();
		if (!Enabled() || !locomotion || locomotion->IsServerWalk() || !locomotion->GetHeroWalk().IsActive()) {
			// The hero stands where its client says. A server walk under way (a charge) goes on from its own
			// timer, as it always did.
			object->SetPositionSimulated(stamp);
			return;
		}

		auto& state = locomotion->GetHeroWalk();
		const auto it = mWalkers.find(object->GetId());
		// An arrived hero still in the air does not resume: its client's mover has arrived and stays where
		// the jump comes down, and the landing moves the walk's end there (Update). INFERRED that a client
		// sends commands in the air at all.
		const bool arrivedInAir = state.IsArrived() && locomotion->IsJumping();
		const float fromEnd = it != mWalkers.end() && !arrivedInAir ? Sideways(stamp, it->second.planEnd) : 0.f;
		locomotion->EndWalk();
		object->SetPositionSimulated(stamp);
		state.Rebase(fromEnd);
		const auto now = utils::get_milliseconds();
		if (state.TakeReplan(now)) {
			Plan(object, now);
		}
	}

	void HeroWalker::Walk(const ObjectPtr& object, const glm::vec3& goal, bool stale, const glm::vec3& stamp) {
		if (!Enabled() || !object) {
			return;
		}
		const auto& locomotion = object->GetLocomotionData();
		if (!locomotion) {
			return;
		}
		// A dead hero's client sends no move (0x4df140 refuses one when the hero's health is at or below 0, the
		// click is dropped): one that comes anyway (built just before the death) starts no walk of the corpse.
		if (object->GetHealth() <= 0) {
			End(object, "dead");
			return;
		}
		if (stale && Sideways(stamp, object->GetPosition()) > heroStaleWalkReach) {
			// Built before the teleport, which stopped the hero on its client where it put it.
			End(object, "stale");
			return;
		}

		// A move replaces whatever the hero walked, a walk the server gave it too (as the untracked walk
		// that took its place did before HERO_WALK). Not stale: from the stamp, where the client says its
		// hero is (Rebase leaves a server walk under way running, and catching it up would put the hero back
		// on the charge's line). Stale: from where the server has it.
		if (stale) {
			locomotion->CatchUpWalk();
			locomotion->EndWalk();
		} else {
			locomotion->EndWalk();
			object->SetPositionSimulated(stamp);
		}
		const auto now = utils::get_milliseconds();
		locomotion->GetHeroWalk().StartPoint(goal, now);
		mWalkers[object->GetId()].planEnd = object->GetPosition();
		if (locomotion->GetHeroWalk().TakeReplan(now)) {
			Plan(object, now);
		}
	}

	void HeroWalker::OnRequest(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, const glm::vec3& targetPoint,
		bool interaction, bool stale, const glm::vec3& stamp, bool busy, std::optional<uint8_t> sync) {
		// A touch or a pickup is checked as any request: whether it pursues is its ability's shouldPursue.
		// The server never holds one (AnswerInteraction answers it at once), so no OnReleased would come for
		// it: it is predicted now, busy or not. INFERRED: the client predicts it when its busy time ends,
		// which is short; predicted now, the server's walk ends or pursues that much early, where held for an
		// OnReleased that never comes it walked on to the old goal until the next command.
		OnClientPrediction(object, abilityId, rank, targetId, targetPoint, stale ? std::nullopt : std::optional<glm::vec3>(stamp),
			busy && !interaction, stale, "request", sync);
	}

	void HeroWalker::OnReleased(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, const glm::vec3& targetPoint,
		std::optional<uint8_t> sync) {
		OnClientPrediction(object, abilityId, rank, targetId, targetPoint, std::nullopt, false, false, "released", sync);
	}

	void HeroWalker::OnAnswer(uint32_t objectId, uint8_t sync, bool accepted) {
		if (const auto it = mInRange.find(objectId); it != mInRange.end() && (accepted || it->second.sync == sync)) {
			mInRange.erase(it);
		}
	}

	void HeroWalker::OnClientPrediction(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, const glm::vec3& targetPoint,
		std::optional<glm::vec3> stamp, bool busy, bool stale, std::string_view when, std::optional<uint8_t> sync) {
		if (!Enabled() || !object) {
			return;
		}
		const auto& locomotion = object->GetLocomotionData();
		if (!locomotion || locomotion->IsServerWalk()) {
			return;
		}
		const bool walking = locomotion->GetHeroWalk().IsActive() || locomotion->IsPlayerWalk();
		const auto ability = mGame.GetLua().GetAbility(abilityId);
		const auto target = targetId != 0 ? mGame.GetObjectManager().Get(targetId) : nullptr;
		// A dead hero's client predicts no request (0x4df1f0: the hero's health at or below 0 refuses it).
		if (object->GetHealth() <= 0) {
			return;
		}
		// Sent while its hero is busy, the client predicts it only once the busy time is over (0x4df1f0
		// against 0x4de940), which is when the server lets the held request go: OnReleased then.
		if (busy) {
			if (walking) {
				mGame.GetLua().Trace(std::format("HREQ object={} ability={} when={} result=deferred effect=keep", object->GetId(), abilityId, when));
			}
			return;
		}

		// Where the client's hero stands when it predicts: the command's stamp, or for a release where the
		// server's walk has it by now.
		if (!stamp) {
			locomotion->CatchUpWalk();
			stamp = object->GetPosition();
		}

		// The client's own check (0x4d5a90 -> 0x4e54d0), in its order. Not modelled: the rank bounds (whether the
		// command's rank is the value the client checked is not confirmed), the two checks the server has no
		// state for (-0x2706, -0x2704; a locked slot is never sent), and 0x9e4990's per-player waiver of cooldown
		// and mana (+0x1245, INFERRED off). Result 4 cannot happen for a hero: 0x9dd800 returns 1 at once when
		// the caster is a player avatar (object +0x5c), without IsAbleToHit. 0x4e54d0 does not test the target's
		// health: the -0x2705 refusal of a basic at a gone or dead target is in the native cast check 0x9e0660
		// only, so a basic at a corpse in reach stops the hero as at a living enemy.
		ClientRequestFacts facts;
		ClientRangeFacts range;
		const int32_t checkRank = std::max(1, rank);
		int allowsMovement = 0;
		bool facesPoint = false;
		if (ability) {
			const auto descriptors = utils::enum_wrapper { ability->GetDescriptors() };
			facts.known = true;
			facts.castReady = mGame.IsCastReady(object, abilityId, checkRank);
			facts.silencedNonBasic = object->GetAttributeValue(AttributeType::Silence) > 1.5258789e-05f && !descriptors.test(Descriptors::IsBasic);
			facts.shouldPursue = ability->ShouldPursue();
			range.melee = descriptors.test(Descriptors::IsMelee);
			// 0x9dddc0's rank fallback; its melee 2.0 is ClientPursuitRange's.
			range.range = ClientRankedRange(ability->GetRange(checkRank), checkRank > 1 ? ability->GetRange(1) : 0.f, checkRank, false);
			range.basic = descriptors.test(Descriptors::IsBasic);
			range.aoe = descriptors.test(Descriptors::IsAoE);
			range.rangeIncrease = object->GetAttributeValue(AttributeType::RangeIncrease);
			range.aoeRadius = object->GetAttributeValue(AttributeType::AoeRadius);
			range.heroFootprint = object->GetFootprintRadius();
			range.point = targetPoint;
			if (target) {
				range.hasTarget = true;
				range.target = target->GetPosition();
				range.targetFootprint = target->GetFootprintRadius();
			}
			facts.inRange = ClientInRange(range, *stamp);
			allowsMovement = ability->AllowsMovement();
			// 0x44e640 against the zero vector: exactly zero does not face.
			facesPoint = ability->FaceTargetOnCreate() && targetPoint != glm::vec3(0.f);
		}
		const auto result = PredictClientRequest(facts);
		// 0x4d5a90 keeps a result 1's sync in the in-range slot (+4, +8) for 3 s (+0x10); a later result
		// leaves it (0x4d5a90 clears only +0x30), an answer clears it (OnAnswer).
		if (result == ClientRequestResult::InRange && sync) {
			mInRange[object->GetId()] = InRangeSlot { *sync, utils::get_milliseconds() + 3000 };
		}
		const bool pursuit = !stale && Config::GetBool(CONFIG_HERO_PURSUIT_WALK);
		const auto effect = DecideRequestEffect(result, allowsMovement, facesPoint, pursuit);
		if (walking || effect == RequestEffect::Follow) {
			mGame.GetLua().Trace(std::format("HREQ object={} ability={} when={} result={} effect={}", object->GetId(), abilityId, when,
				ClientRequestResultName(result), RequestEffectName(effect)));
		}
		if (effect == RequestEffect::Keep || (effect == RequestEffect::End && !walking)) {
			return;
		}
		End(object, result == ClientRequestResult::Pursue ? "pursuit" : "request", stamp);
		if (effect != RequestEffect::Follow) {
			return;
		}
		// The client's pursuit (0x4d5a90 result 3): after the target object to both footprints + 0.9 x range
		// (0xa149c0, flags 0x81), or to a point to the hero's footprint + range (0xa148c0, flags 1). A type 1
		// or 2 for it, or a hold, only clears the client's slots (0x4d64d0 cases 1 and 2): its mover walks
		// on, and so does a type 8, unless an earlier result 1 still waits for its answer (OnPursuit). The
		// retry on arrival ends it.
		object->SetPositionSimulated(*stamp);
		// 0x4d5a90 pursues with 0x9dddc0(rank), the bare ranked range: not the in-range test's, which
		// RangeIncrease and AoeRadius grow.
		const float reach = ClientPursuitRange(range);
		if (target) {
			StartFollow(object, targetId, object->GetFootprintRadius() + target->GetFootprintRadius() + 0.9f * reach);
		} else {
			const auto now = utils::get_milliseconds();
			locomotion->EndWalk();
			locomotion->GetHeroWalk().StartPoint(targetPoint, now, true, object->GetFootprintRadius() + reach);
			mWalkers[object->GetId()].planEnd = object->GetPosition();
			if (locomotion->GetHeroWalk().TakeReplan(now)) {
				Plan(object, now);
			}
		}
	}

	void HeroWalker::StartFollow(const ObjectPtr& object, uint32_t targetId, float stop) {
		const auto& locomotion = object->GetLocomotionData();
		const auto now = utils::get_milliseconds();
		locomotion->CatchUpWalk();
		locomotion->EndWalk();
		locomotion->GetHeroWalk().StartFollow(targetId, stop, now);
		mWalkers[object->GetId()].planEnd = object->GetPosition();
		if (locomotion->GetHeroWalk().TakeReplan(now)) {
			Plan(object, now);
		}
	}

	void HeroWalker::OnPursuit(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, std::optional<uint8_t> sync) {
		(void)sync;
		if (!object) {
			return;
		}
		// 0x4d64d0 case 8 re-aims only with the in-range slot (+4) set, whatever its sync, and clears it.
		bool slot = false;
		if (const auto it = mInRange.find(object->GetId()); it != mInRange.end()) {
			slot = utils::get_milliseconds() < it->second.untilMs;
			mInRange.erase(it);
		}
		if (!Enabled() || !Config::GetBool(CONFIG_HERO_PURSUIT_WALK)) {
			return;
		}
		const auto& locomotion = object->GetLocomotionData();
		const auto target = mGame.GetObjectManager().Get(targetId);
		const auto ability = mGame.GetLua().GetAbility(abilityId);
		if (!locomotion || locomotion->IsServerWalk() || !target || !ability || object->GetHealth() <= 0) {
			return;
		}
		if (!slot) {
			// The client predicted no result 1 that waits: its own pursuit (result 3, 0.9 x range) goes on, or
			// it walks as it did.
			mGame.GetLua().Trace(std::format("HREQ object={} ability={} when=reply8 result=noslot effect=keep", object->GetId(), abilityId));
			return;
		}
		// 0x4d64d0 case 8 re-aims with the slot's range (+0x50, 0x9dddc0(rank)): the ranked range, the melee 2.0
		// included.
		const int32_t checkRank = std::max(1, rank);
		ClientRangeFacts range;
		range.melee = utils::enum_wrapper { ability->GetDescriptors() }.test(Descriptors::IsMelee);
		range.range = ClientRankedRange(ability->GetRange(checkRank), checkRank > 1 ? ability->GetRange(1) : 0.f, checkRank, false);
		StartFollow(object, targetId, object->GetFootprintRadius() + target->GetFootprintRadius() + ClientPursuitRange(range));
	}

	void HeroWalker::End(const ObjectPtr& object, std::string_view cause, std::optional<glm::vec3> at) {
		if (!Enabled() || !object) {
			return;
		}
		const auto& locomotion = object->GetLocomotionData();
		if (!locomotion) {
			return;
		}
		auto& state = locomotion->GetHeroWalk();
		mWalkers.erase(object->GetId());
		if (locomotion->IsServerWalk()) {
			state.End();
			return;
		}
		if (!state.IsActive() && !locomotion->IsPlayerWalk()) {
			return;
		}
		if (!at) {
			locomotion->CatchUpWalk();
			at = object->GetPosition();
		}
		state.End();
		locomotion->EndWalk();
		object->SetPositionSimulated(*at);
		mGame.GetLua().Trace(std::format("HWALK object={} end={} at={:.2f},{:.2f},{:.2f}", object->GetId(), cause, at->x, at->y, at->z));
	}

	void HeroWalker::Update(uint64_t nowMs) {
		UpdateServerMoves(nowMs);
		const bool enabled = Enabled();
		std::vector<uint32_t> ids;
		ids.reserve(mWalkers.size());
		for (const auto& [id, _] : mWalkers) {
			ids.push_back(id);
		}
		for (const auto id : ids) {
			const auto object = mGame.GetObjectManager().Get(id);
			if (!object || object->IsMarkedForDeletion() || !object->GetLocomotionData() ||
				!object->GetLocomotionData()->GetHeroWalk().IsActive()) {
				mWalkers.erase(id);
				continue;
			}
			auto& locomotion = *object->GetLocomotionData();
			auto& state = locomotion.GetHeroWalk();
			if (!enabled) {
				// Switched off (a self-check's guard): the hero stops where the walk has it.
				locomotion.CatchUpWalk();
				state.End();
				locomotion.EndWalk();
				mWalkers.erase(id);
				continue;
			}
			if (locomotion.IsServerWalk()) {
				state.End();
				mWalkers.erase(id);
				continue;
			}
			// A jump the server gave the hero flies first; the client's walk command stays (ObjectJump
			// 0x5390f0 leaves it), so the walk goes on toward the same goal after the landing. The jump
			// ended the tracked walk (Locomotion::Jump), so the first tick on the ground plans again at
			// once, whenever the last plan was: else a short hop landing before the next 250 ms plan was
			// due read as an arrived walk, and the server's hero stayed at the landing for good.
			const auto jumps = locomotion.GetJumpCount();
			if (locomotion.IsJumping()) {
				auto& walker = mWalkers[id];
				walker.flew = true;
				walker.jumps = jumps;
				walker.counted = true;
				continue;
			}
			// A jump short enough to start and land between two ticks (a short pull) is never seen in the
			// air; its count tells it, as ServerMoveTrack's does.
			if (auto& walker = mWalkers[id]; walker.counted && walker.jumps != jumps) {
				walker.flew = true;
			}
			mWalkers[id].jumps = jumps;
			mWalkers[id].counted = true;
			if (auto& walker = mWalkers[id]; walker.flew) {
				walker.flew = false;
				// A walk that had arrived stays arrived where the jump came down: its client's mover does
				// not plan again (herowalk.h), so the 0.5 m resume rule measures from the landing. Else the
				// next stamp there (a Cancel, a refused request) read as the jump's length short of the old
				// end and walked the hero back toward its old goal.
				if (state.IsArrived()) {
					walker.planEnd = object->GetPosition();
				}
				state.ReplanNow();
			}
			if (state.TakeReplan(nowMs)) {
				Plan(object, nowMs);
			}
			// Arrived: the last plan reached the goal (not only the window's edge), the walk is over and the
			// hero stands at that plan's end (not somewhere else something else put it).
			const auto it = mWalkers.find(id);
			if (it != mWalkers.end() && state.GetKind() == HeroWalkState::Kind::Point && !locomotion.IsPlayerWalk() &&
				!it->second.windowed && Sideways(object->GetPosition(), it->second.planEnd) <= heroArrivedTolerance) {
				state.MarkArrived();
			}
			// Every 250 ms while it walks, and once when it ended (HPOS, docs/sync.md).
			if (locomotion.TakePositionTrace(nowMs, locomotion.IsPlayerWalk())) {
				const auto& at = object->GetPosition();
				// A follow's goal is its target, where it is now.
				glm::vec3 goal = state.GetGoal();
				if (state.GetKind() == HeroWalkState::Kind::Follow) {
					if (const auto target = mGame.GetObjectManager().Get(state.GetTargetId())) {
						goal = target->GetPosition();
					}
				}
				mGame.GetLua().Trace(std::format("HPOS object={} at={:.2f},{:.2f},{:.2f} goal={:.2f},{:.2f},{:.2f} speed={:.2f} left={:.2f} kind={}",
					id, at.x, at.y, at.z, goal.x, goal.y, goal.z, locomotion.GetWalkSpeedNow(), locomotion.GetWalkDistanceLeft(),
					state.GetKind() == HeroWalkState::Kind::Follow ? std::format("follow target={}", state.GetTargetId()) :
						std::string(state.IsArrived() ? "arrived" : "point")));
			}
		}
	}

	std::optional<std::vector<glm::vec3>> HeroWalker::PlanServerMove(const ObjectPtr& object, const glm::vec3& goal, float stop,
		uint32_t targetId, bool trace) const {
		const auto* mesh = mGame.GetNavMesh();
		if (!Config::GetBool(CONFIG_HERO_MESH_MOVES) || !object || !mesh || !mesh->IsLoaded()) {
			return std::nullopt;
		}
		// From where a jump in flight comes down (as Plan and PlanWalkerWalk), not the point in the air.
		const auto& locomotion = object->GetLocomotionData();
		const auto from = locomotion ? locomotion->GetWalkStart() : object->GetPosition();
		// A point goal is clamped to the window only when something plans it again (0x9e8700 windows a
		// player avatar's goal with no target); planned once, it must reach the goal.
		const bool windowed = Config::GetBool(CONFIG_HERO_MOVE_REPLAN) && ServerMoveWindowed(targetId);
		// Closed horde doors stop it as they stop the hero's own walks (PlanHeroWalk). INFERRED, as there.
		const auto* encounters = mGame.GetEncounters();
		const auto doors = encounters ? encounters->GetClosedDoorBoxes() : std::vector<GroundBox> {};
		auto result = PlanHeroWalk(mesh, object->GetFootprintRadius(), from, goal, stop, windowed, doors);
		if (trace) {
			mGame.GetLua().Trace(std::format("HNAV object={} route={} layer={} points={} window={} cut={} server=1", object->GetId(),
				WalkRouteName(result.plan.route), result.plan.layer, result.plan.points.size(), result.windowed ? 1 : 0, result.cut ? 1 : 0));
		}
		return std::move(result.plan.points);
	}

	void HeroWalker::TrackServerMove(const ObjectPtr& object, const glm::vec3& goal, float stop, uint32_t targetId, uint32_t goalFlags,
		bool walks) {
		if (!object) {
			return;
		}
		const auto& locomotion = object->GetLocomotionData();
		if (!Config::GetBool(CONFIG_HERO_MOVE_REPLAN) || !walks || !locomotion || !locomotion->IsServerWalk()) {
			mServerMoves.erase(object->GetId());
			return;
		}
		ServerMoveTrack track;
		track.goal = goal;
		track.stop = stop;
		track.targetId = targetId;
		track.follow = ServerMoveFollows(targetId, goalFlags);
		const auto& path = locomotion->GetWalkPath();
		// Clamped as PlanServerMove clamps it (WindowGoal): only a planned walk is (a straight line never is).
		track.windowed = Config::GetBool(CONFIG_HERO_MESH_MOVES) && mGame.GetNavMesh() && mGame.GetNavMesh()->IsLoaded() &&
			ServerMoveWindowed(targetId) && !path.empty() && Sideways(path.front(), goal) > heroGoalWindow;
		track.nextMs = utils::get_milliseconds() + heroReplanMs;
		track.walkGoal = locomotion->GetWalkGoal();
		track.walkStop = locomotion->GetWalkStop();
		track.jumps = locomotion->GetJumpCount();
		mServerMoves[object->GetId()] = track;
	}

	void HeroWalker::UpdateServerMoves(uint64_t nowMs) {
		const bool on = Config::GetBool(CONFIG_HERO_MOVE_REPLAN);
		for (auto it = mServerMoves.begin(); it != mServerMoves.end();) {
			const auto object = mGame.GetObjectManager().Get(it->first);
			auto& track = it->second;
			Locomotion* locomotion = object && object->GetLocomotionData() ? object->GetLocomotionData().get() : nullptr;
			if (!on || !object || object->IsMarkedForDeletion() || !locomotion) {
				it = mServerMoves.erase(it);
				continue;
			}
			// A jump (a knockback) ended the walk (Locomotion::Jump), but the client's mover keeps the command
			// through it (ObjectJump 0x5390f0) and walks on once it lands: so does the server, unless something
			// else took its place in the meantime (a player's move, a stop: 0x020 and no target).
			// INFERRED: the native server's own jump start (0xa15240) clears its mover's command (+0x144, +0x1a4,
			// +0x1a8), so whether its charge went on after a knockback is not known; the server follows the
			// hero's client here, which is authoritative for its hero and keeps the command.
			if (locomotion->IsJumping() && !locomotion->IsWalking()) {
				track.flew = true;
				track.jumps = locomotion->GetJumpCount();
				++it;
				continue;
			}
			// A jump that started and landed between two ticks (shorter than one): never seen in the air.
			if (locomotion->GetJumpCount() != track.jumps) {
				track.jumps = locomotion->GetJumpCount();
				track.flew = true;
			}
			bool resumes = false;
			if (track.flew) {
				track.flew = false;
				const auto flags = locomotion->GetGoalFlags();
				resumes = !locomotion->IsWalking() && !locomotion->GetHeroWalk().IsActive() && IsWalkFlags(flags) && !(flags & 0x020) &&
					locomotion->GetTargetId() == track.targetId;
			}
			// Over: arrived, stopped, teleported, or replaced (a player's move, another server move).
			if (!resumes && (!locomotion->IsServerWalk() || !locomotion->IsWalkingTo(track.walkGoal, track.walkStop))) {
				it = mServerMoves.erase(it);
				continue;
			}
			std::optional<glm::vec3> targetAt;
			if (track.follow) {
				if (const auto target = mGame.GetObjectManager().Get(track.targetId); target && !target->IsMarkedForDeletion()) {
					targetAt = target->GetPosition();
				}
			}
			auto step = track.Step(nowMs, targetAt);
			if (resumes && step == ServerMoveStep::Keep) {
				// Planned again from the landing, whatever the target did and the timer says.
				step = ServerMoveStep::Replan;
			}
			if (step == ServerMoveStep::Keep) {
				++it;
				continue;
			}
			locomotion->CatchUpWalk();
			if (step == ServerMoveStep::Stop) {
				// The client's mover stops a walk whose target is gone (0x9ea1a0), where the hero is.
				locomotion->EndWalk();
				const auto& at = object->GetPosition();
				mGame.GetLua().Trace(std::format("HWALK object={} end=target at={:.2f},{:.2f},{:.2f} server=1", it->first, at.x, at.y, at.z));
				it = mServerMoves.erase(it);
				continue;
			}
			const auto goal = track.follow ? *targetAt : track.goal;
			const auto from = locomotion->GetWalkStart();
			if (auto path = PlanServerMove(object, goal, track.stop, track.targetId, false)) {
				track.windowed = ServerMoveWindowed(track.targetId) && Sideways(from, goal) > heroGoalWindow;
				locomotion->StartTrackedWalk(std::move(*path), goal, track.stop);
			} else {
				track.windowed = false;
				locomotion->StartTrackedWalk(from, StopShort(from, goal, track.stop));
			}
			track.goal = goal;
			track.walkGoal = locomotion->GetWalkGoal();
			track.walkStop = locomotion->GetWalkStop();
			const auto& end = locomotion->GetWalkEnd();
			mGame.GetLua().Trace(std::format("HMOVE object={} goal={:.2f},{:.2f},{:.2f} end={:.2f},{:.2f},{:.2f} window={} after={}", it->first,
				goal.x, goal.y, goal.z, end.x, end.y, end.z, track.windowed ? 1 : 0, track.follow ? track.targetId : 0));
			++it;
		}
	}

	std::optional<glm::vec3> HeroWalker::LandJump(const ObjectPtr& object, const glm::vec3& target) const {
		const auto* mesh = mGame.GetNavMesh();
		if (!Config::GetBool(CONFIG_HERO_MESH_MOVES) || !object || !object->IsPlayerControlled() || !mesh || !mesh->IsLoaded()) {
			return target;
		}
		const auto landed = LandOnMesh(mesh, mesh->LayerForRadius(object->GetFootprintRadius()), object->GetPosition(), target);
		if (!landed) {
			mGame.GetLua().Trace(std::format("HLAND object={} target={:.2f},{:.2f},{:.2f} landed=none", object->GetId(), target.x, target.y, target.z));
			return std::nullopt;
		}
		if (glm::length(glm::vec2(*landed - target)) > 0.01f) {
			mGame.GetLua().Trace(std::format("HLAND object={} target={:.2f},{:.2f},{:.2f} landed={:.2f},{:.2f},{:.2f}", object->GetId(), target.x,
				target.y, target.z, landed->x, landed->y, landed->z));
		}
		return landed;
	}

	void HeroWalker::TraceJumpStart(const ObjectPtr& object, std::string_view kind, const glm::vec3& from) const {
		if (!object || !object->IsPlayerControlled()) {
			return;
		}
		const auto stamp = mGame.GetHeroPositionCheck().GetLastStamp(object->GetId());
		if (!stamp) {
			return;
		}
		const auto now = utils::get_milliseconds();
		mGame.GetLua().Trace(std::format("HJUMP object={} kind={} from={:.2f},{:.2f},{:.2f} stamp={:.2f},{:.2f},{:.2f} gap={:.2f} age={}",
			object->GetId(), kind, from.x, from.y, from.z, stamp->first.x, stamp->first.y, stamp->first.z, Sideways(from, stamp->first),
			now > stamp->second ? now - stamp->second : 0));
	}

	std::optional<glm::vec3> HeroWalker::GetPlanEnd(uint32_t objectId) const {
		if (const auto it = mWalkers.find(objectId); it != mWalkers.end()) {
			return it->second.planEnd;
		}
		return std::nullopt;
	}

	void HeroWalker::Plan(const ObjectPtr& object, uint64_t nowMs) {
		(void)nowMs;
		auto& locomotion = *object->GetLocomotionData();
		auto& state = locomotion.GetHeroWalk();
		// The walk so far first: StartTrackedWalk restarts the walk's clock, so the time since this hero's
		// last AdvanceWalk (the NPC walkers' update ran in between) would be lost on every re-plan. Nothing
		// after Rebase, Walk or a pursuit's start, which have just ended the walk.
		locomotion.CatchUpWalk();
		// From where a jump in flight comes down, else where the hero is (the walk waits for the landing).
		const auto from = locomotion.GetWalkStart();
		glm::vec3 goal = state.GetGoal();
		// A move's is 0; a pursuit of a point stops short of it.
		float stop = state.GetStop();
		if (state.GetKind() == HeroWalkState::Kind::Follow) {
			// Only a target that is gone ends it. One that died stays a corpse and is still followed: the
			// client's arrival pump (0x4d5f50) checks only the range (0x9de710) and sends the retry when the
			// hero gets there, whose OnRequest ends the walk. INFERRED: that the client's mover goes on after a
			// dead target (its follow keeps the target id; no death test was found on that path).
			const auto target = mGame.GetObjectManager().Get(state.GetTargetId());
			if (!target || target->IsMarkedForDeletion()) {
				End(object, "target");
				return;
			}
			goal = target->GetPosition();
			stop = state.GetStop();
		}

		const auto* encounters = mGame.GetEncounters();
		const auto doors = encounters ? encounters->GetClosedDoorBoxes() : std::vector<GroundBox> {};
		auto result = PlanHeroWalk(mGame.GetNavMesh(), object->GetFootprintRadius(), from, goal, stop, state.IsWindowed(), doors);
		auto& walker = mWalkers[object->GetId()];
		walker.planEnd = result.plan.points.empty() ? from : result.plan.points.back();
		// A route that changed (not every re-plan): HNAV, docs/sync.md.
		if (!walker.planned || walker.route != result.plan.route || walker.window != result.windowed || walker.cut != result.cut) {
			mGame.GetLua().Trace(std::format("HNAV object={} route={} layer={} points={} window={} cut={}", object->GetId(),
				WalkRouteName(result.plan.route), result.plan.layer, result.plan.points.size(), result.windowed ? 1 : 0, result.cut ? 1 : 0));
		}
		walker.planned = true;
		walker.route = result.plan.route;
		walker.window = result.windowed;
		walker.cut = result.cut;
		// PlanWalk falls back to a straight line when the hero cannot be placed on the mesh (offmesh) or the
		// search gives up (nopath): right for an NPC, never held still, but a hero walked straight could
		// cross walls or the void into a trigger on another island. Its client walks it on its own graph,
		// which the server does not know there: the hero stays where the server has it now, as before
		// HERO_WALK, until the next command places it again.
		// Nor without a loaded mesh at all (a level whose navmesh is missing or failed to load): PlanWalk's
		// straight line could take the hero through walls onto pads and gates, where base4 held it on its
		// stamps. HERO_WALK_WITHOUT_MESH walks it straight there anyway (the self-checks' open ground).
		const auto* mesh = mGame.GetNavMesh();
		const bool loaded = mesh && mesh->IsLoaded();
		if ((loaded && (result.plan.route == WalkRoute::OffMesh || result.plan.route == WalkRoute::NoPath)) ||
			(!loaded && !Config::GetBool(CONFIG_HERO_WALK_WITHOUT_MESH))) {
			End(object, "nomesh");
			return;
		}
		// A windowed plan that cannot get any further (the island ends) counts as arrived.
		// One a closed door cut keeps planning: the client's mover pushes on against the door and walks on
		// once it opens.
		walker.windowed = (result.windowed && Sideways(walker.planEnd, from) > heroArrivedTolerance) || result.cut;
		locomotion.StartTrackedWalk(std::move(result.plan.points), goal, stop, WalkOrigin::Player);
	}
}
