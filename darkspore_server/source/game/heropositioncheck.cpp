// Include
#include "heropositioncheck.h"

#include "attributes.h"
#include "config.h"
#include "instance.h"
#include "locomotion.h"
#include "lua.h"
#include "navmesh.h"
#include "object.h"

#include "utils/functions.h"

#include <algorithm>
#include <format>

// Game
namespace Game {
	namespace {
		const char* WalkKind(const Locomotion& locomotion) {
			if (locomotion.IsJumping()) {
				return "jump";
			}
			if (locomotion.IsServerWalk()) {
				return "server";
			}
			switch (locomotion.GetHeroWalk().GetKind()) {
				case HeroWalkState::Kind::Point: return locomotion.IsPlayerWalk() ? "point" : "arrived";
				case HeroWalkState::Kind::Follow: return "follow";
				case HeroWalkState::Kind::None: break;
			}
			return "none";
		}
	}

	HeroPositionCheck::HeroPositionCheck(Instance& game) : mGame(game) {}

	DriftResult HeroPositionCheck::Judge(const ObjectPtr& object, uint32_t type, uint32_t held, const glm::vec3& stamp, bool stale) {
		DriftResult result;
		if (!object || !object->GetLocomotionData()) {
			return result;
		}
		const auto& locomotion = *object->GetLocomotionData();
		const auto now = utils::get_milliseconds();
		auto& anchor = mAnchors[object->GetId()];
		const bool hasAnchor = anchor.atMs != 0;

		DriftInput input;
		input.tracked = locomotion.PositionNow();
		input.stamp = stamp;
		input.hasAnchor = hasAnchor;
		input.previousAnchor = anchor.stamp;
		input.dtMs = hasAnchor ? now - anchor.atMs : 0;
		const float fastest = std::max(object->GetAttributeValue(AttributeType::NonCombatSpeed), object->GetAttributeValue(AttributeType::CombatSpeed));
		input.maxSpeed = fastest * std::max(1.f, 1.f + object->GetAttributeValue(AttributeType::MovementSpeedBuff));
		if (const auto* mesh = mGame.GetNavMesh(); mesh && mesh->IsLoaded()) {
			const auto layer = mesh->LayerForRadius(object->GetFootprintRadius());
			const auto spot = mesh->Locate(stamp, layer, NavMesh::defaultProjectDistance);
			input.offMesh = spot ? spot->distance : NavMesh::defaultProjectDistance;
		}
		// A teleport since the last anchor raised the stamp (0xa09b39); a stale stamp is from before it.
		input.excused = stale || anchor.excused || (hasAnchor && object->GetInputSyncStamp() != anchor.inputSyncStamp) ||
			locomotion.IsServerWalk() || locomotion.IsJumping();
		result = JudgeStamp(input);
		mSummary.Add(object->GetId(), result);

		mGame.GetLua().Trace(std::format(
			"DRIFT object={} type={} held={} dt={} drift={:.2f} dz={:.2f} server={:.2f},{:.2f},{:.2f} stamp={:.2f},{:.2f},{:.2f} speed={:.2f} walk={} flag={}{}",
			object->GetId(), type, held, input.dtMs, result.drift, result.dz, input.tracked.x, input.tracked.y, input.tracked.z, stamp.x, stamp.y,
			stamp.z, locomotion.GetWalkSpeedNow(), WalkKind(locomotion), DriftFlagName(result.flag), stale ? " stale=1" : ""));

		if (!stale) {
			anchor.stamp = stamp;
			anchor.atMs = now;
			anchor.inputSyncStamp = object->GetInputSyncStamp();
			anchor.excused = false;
		}
		return result;
	}

	bool HeroPositionCheck::Enforce(const ObjectPtr& object, const DriftResult& result) {
		if (!object || !object->GetLocomotionData() || !ShouldRefuse(result.flag, Config::GetBool(CONFIG_HERO_POSITION_ENFORCE))) {
			return false;
		}
		const auto& locomotion = object->GetLocomotionData();
		locomotion->CatchUpWalk();
		const auto at = object->GetPosition();
		// As nLocomotion.TeleportObject: the stamp goes up (0xa09b39), the hero stops there and every client
		// gets the ObjectTeleport (0xa20110), the hero's own too (0x5392f0).
		object->SetInputSyncStamp(object->GetInputSyncStamp() + 1);
		locomotion->TeleportAndFace(at, glm::vec3(0.f));
		mGame.MoveObject(object, *locomotion, Instance::MoveOrigin::Server, "enforce");
		mGame.GetLua().Trace(std::format("ENFORCE object={} flag={} at={:.2f},{:.2f},{:.2f}", object->GetId(), DriftFlagName(result.flag), at.x, at.y,
			at.z));
		// Its next stamp comes after the snap.
		Excuse(object->GetId());
		return true;
	}

	void HeroPositionCheck::Excuse(uint32_t objectId) {
		if (const auto it = mAnchors.find(objectId); it != mAnchors.end()) {
			it->second.excused = true;
		}
	}

	std::optional<std::pair<glm::vec3, uint64_t>> HeroPositionCheck::GetLastStamp(uint32_t objectId) const {
		if (const auto it = mAnchors.find(objectId); it != mAnchors.end() && it->second.atMs != 0) {
			return std::make_pair(it->second.stamp, it->second.atMs);
		}
		return std::nullopt;
	}

	void HeroPositionCheck::Tick(uint64_t nowMs) {
		if (!mSummary.Due(nowMs)) {
			return;
		}
		for (const auto& line : mSummary.TakeLines()) {
			mGame.GetLua().Trace("DRIFTSUM " + line);
		}
	}
}
