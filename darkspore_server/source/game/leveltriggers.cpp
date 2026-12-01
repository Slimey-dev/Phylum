// Include
#include "leveltriggers.h"

#include "director.h"

#include <algorithm>
#include <cmath>

// Game
namespace Game {
	TriggerArea LevelTriggerArea(const TriggerVolumeData& volume, const glm::vec3& position, const glm::vec3& rotationDegrees) {
		const glm::vec3 center = position + volume.GetOffset();
		switch (volume.GetShape()) {
			case TriggerVolumeShape::Box: {
				// An object faces +Y; the marker turns it about the up axis.
				const float yaw = glm::radians(rotationDegrees.z);
				const glm::vec3 facing(-std::sin(yaw), std::cos(yaw), 0.f);
				const glm::vec3 halfSize(volume.GetBoxWidth() * 0.5f, volume.GetBoxLength() * 0.5f, volume.GetBoxHeight() * 0.5f);
				return TriggerArea::Box(center, halfSize, facing);
			}

			case TriggerVolumeShape::Capsule:
				return TriggerArea::Sphere(center, volume.GetCapsuleRadius());

			default:
				return TriggerArea::Sphere(center, volume.GetSphereRadius());
		}
	}

	float SpawnTriggerReach(const TriggerVolumeData& volume) {
		switch (volume.GetShape()) {
			case TriggerVolumeShape::Box:
				return std::sqrt(volume.GetBoxWidth() * volume.GetBoxWidth() + volume.GetBoxLength() * volume.GetBoxLength());

			case TriggerVolumeShape::Capsule:
				return volume.GetCapsuleRadius();

			default:
				return volume.GetSphereRadius();
		}
	}

	bool IsEncounterMarker(const Marker& marker) {
		const auto kind = ClassifySpawnMarker(marker.GetNoun());
		return marker.GetSpawnTrigger() && (kind == DirectorSpawnKind::HordeTrigger || kind == DirectorSpawnKind::Boss);
	}

	std::vector<SpawnTriggerArea> SpawnTriggerAreas(const Markerset& markerset) {
		std::vector<SpawnTriggerArea> areas;
		for (const auto& marker : markerset.GetMarkers()) {
			if (IsEncounterMarker(*marker)) {
				areas.push_back({ marker->GetPosition(), SpawnTriggerReach(marker->GetSpawnTrigger()->GetTriggerVolume()) });
			}
		}
		return areas;
	}

	bool InSpawnTriggerArea(const glm::vec3& position, const std::vector<SpawnTriggerArea>& areas) {
		return std::ranges::any_of(areas, [&position](const SpawnTriggerArea& area) {
			return glm::distance(position, area.center) <= area.radius;
		});
	}

	// LevelTriggers
	uint32_t LevelTriggers::Add(const LevelTriggerSpec& spec) {
		while (mNextHandle == 0 || mTriggers.contains(mNextHandle)) {
			++mNextHandle;
		}

		const uint32_t handle = mNextHandle++;
		mTriggers.emplace(handle, Trigger { spec, {}, {}, {}, false });
		return handle;
	}

	bool LevelTriggers::Remove(uint32_t handle) {
		return mTriggers.erase(handle) > 0;
	}

	const LevelTriggerSpec* LevelTriggers::Get(uint32_t handle) const {
		const auto it = mTriggers.find(handle);
		return it != mTriggers.end() ? &it->second.spec : nullptr;
	}

	bool LevelTriggers::HasFired(uint32_t handle) const {
		const auto it = mTriggers.find(handle);
		return it != mTriggers.end() && it->second.fired;
	}

	void LevelTriggers::Rearm(uint32_t handle) {
		if (const auto it = mTriggers.find(handle); it != mTriggers.end()) {
			it->second.fired = false;
		}
	}

	size_t LevelTriggers::Count() const {
		return mTriggers.size();
	}

	bool LevelTriggers::PassesEnter(Trigger& trigger, int32_t playerSlot, uint32_t players) {
		const bool isPlayer = playerSlot >= 0 && playerSlot < static_cast<int32_t>(playerSlots);
		switch (trigger.spec.activation) {
			case TriggerVolumeActivationType::AnyObject:
				return true;

			case TriggerVolumeActivationType::Player:
				return isPlayer;

			case TriggerVolumeActivationType::FirstPlayerIn: {
				if (!isPlayer) {
					return false;
				}
				// 0xa160a0 asks whether a player is inside before this one is marked.
				const bool nobodyInside = std::ranges::none_of(trigger.playersInside, [](bool inside) { return inside; });
				trigger.playersInside[playerSlot] = true;
				return nobodyInside;
			}

			case TriggerVolumeActivationType::AllPlayers: {
				if (!isPlayer) {
					return false;
				}
				// 0xa160e0: every player is now inside. INFERRED: against the players in the game.
				trigger.playersInside[playerSlot] = true;
				const auto inside = std::ranges::count(trigger.playersInside, true);
				return static_cast<uint32_t>(inside) >= std::max<uint32_t>(players, 1);
			}
		}
		return false;
	}

	bool LevelTriggers::PassesExit(Trigger& trigger, int32_t playerSlot) {
		const bool isPlayer = playerSlot >= 0 && playerSlot < static_cast<int32_t>(playerSlots);
		switch (trigger.spec.activation) {
			case TriggerVolumeActivationType::AnyObject:
				return true;

			case TriggerVolumeActivationType::Player:
				return isPlayer;

			case TriggerVolumeActivationType::FirstPlayerIn:
				if (!isPlayer) {
					return false;
				}
				// The last player out
				trigger.playersInside[playerSlot] = false;
				return std::ranges::none_of(trigger.playersInside, [](bool inside) { return inside; });

			case TriggerVolumeActivationType::AllPlayers:
				if (!isPlayer) {
					return false;
				}
				trigger.playersInside[playerSlot] = false;
				return true;
		}
		return false;
	}

	void LevelTriggers::Enter(uint32_t handle, Trigger& trigger, const TriggerOccupant& occupant, uint32_t players,
		std::vector<LevelTriggerEvent>& events
	) {
		if (!PassesEnter(trigger, occupant.playerSlot, players)) {
			return;
		}

		// With a dwell the enter waits for its timer (0xa16810 -> 0xa16260).
		if (trigger.spec.dwellSeconds > 0.f) {
			trigger.timers.push_back({ occupant.id, 0.f, false });
			return;
		}
		events.push_back({ handle, occupant.id, true });
	}

	void LevelTriggers::Exit(uint32_t handle, Trigger& trigger, uint32_t objectId, int32_t playerSlot,
		std::vector<LevelTriggerEvent>& events
	) {
		if (!PassesExit(trigger, playerSlot)) {
			return;
		}

		if (trigger.spec.dwellSeconds <= 0.f) {
			events.push_back({ handle, objectId, false });
			return;
		}

		// 0xa168a0: the timer of that object (types 0 and 1) or of the trigger (2 and 3, 0xa163b0).
		// Its exit fires only if its dwell had run out; the timer goes either way.
		const bool byObject = trigger.spec.activation == TriggerVolumeActivationType::AnyObject
			|| trigger.spec.activation == TriggerVolumeActivationType::Player;
		const auto timer = std::ranges::find_if(trigger.timers, [&](const DwellTimer& candidate) {
			return !byObject || candidate.objectId == objectId;
		});
		if (timer == trigger.timers.end()) {
			return;
		}
		if (timer->elapsed > trigger.spec.dwellSeconds) {
			events.push_back({ handle, objectId, false });
		}
		trigger.timers.erase(timer);
	}

	std::vector<LevelTriggerEvent> LevelTriggers::Update(const std::vector<TriggerOccupant>& occupants, uint32_t players, float elapsedSeconds) {
		std::vector<LevelTriggerEvent> events;
		for (auto& [handle, trigger] : mTriggers) {
			// Timers started before this tick count it. INFERRED: the client's timer update is not
			// known, only that a dwell's enter waits until its time is up and its exit needs it up.
			for (auto& timer : trigger.timers) {
				timer.elapsed += elapsedSeconds;
				if (!timer.entered && timer.elapsed >= trigger.spec.dwellSeconds) {
					timer.entered = true;
					events.push_back({ handle, timer.objectId, true });
				}
			}

			std::vector<uint32_t> inside;
			for (const auto& occupant : occupants) {
				if (trigger.spec.area.Touches(occupant.position, occupant.bodyRadius)) {
					inside.push_back(occupant.id);
				}
			}

			const auto changes = trigger.occupancy.Update(inside);
			for (uint32_t id : changes.exited) {
				// The slot it had when it came in; it may be gone from the occupants now.
				int32_t slot = -1;
				for (const auto& occupant : occupants) {
					if (occupant.id == id) {
						slot = occupant.playerSlot;
					}
				}
				if (const auto known = mSlots.find(id); slot < 0 && known != mSlots.end()) {
					slot = known->second;
				}
				Exit(handle, trigger, id, slot, events);
			}
			for (uint32_t id : changes.entered) {
				const auto occupant = std::ranges::find_if(occupants, [id](const TriggerOccupant& candidate) { return candidate.id == id; });
				if (occupant->playerSlot >= 0) {
					mSlots[id] = occupant->playerSlot;
				}
				Enter(handle, trigger, *occupant, players, events);
			}
		}
		return events;
	}

	std::vector<LevelTriggerEvent> LevelTriggers::OnObjectRemoved(uint32_t objectId, int32_t playerSlot) {
		std::vector<LevelTriggerEvent> events;
		if (const auto known = mSlots.find(objectId); playerSlot < 0 && known != mSlots.end()) {
			playerSlot = known->second;
		}
		for (auto& [handle, trigger] : mTriggers) {
			if (trigger.occupancy.Remove(objectId)) {
				Exit(handle, trigger, objectId, playerSlot, events);
			}
		}
		mSlots.erase(objectId);
		return events;
	}

	void LevelTriggers::Fire(const LevelTriggerEvent& event, LevelTriggerHandler& handler) {
		const auto it = mTriggers.find(event.handle);
		if (it == mTriggers.end() || (it->second.spec.onceOnly && it->second.fired)) {
			return;
		}

		// A copy: a callback may remove this trigger, so it is found again by its handle after each.
		const LevelTriggerCallbacks callbacks = event.enter ? it->second.spec.enter : it->second.spec.exit;
		const auto markFired = [this, &event] {
			if (const auto found = mTriggers.find(event.handle); found != mTriggers.end()) {
				found->second.fired = true;
			}
		};

		const std::optional<bool> native = callbacks.native.empty()
			? std::nullopt
			: handler.CallNative(callbacks.native, event.handle, event.objectId);

		bool ran = false;
		if (callbacks.event.empty()) {
			if (native) {
				ran = true;
				if (*native) {
					markFired();
				}
			}
		} else if (!native || *native) {
			ran = true;
			handler.RaiseEvent(callbacks.event, event.handle, event.objectId);
			markFired();
		} else {
			ran = true;
		}

		if (!callbacks.lua.empty() && handler.CallLua(callbacks.lua, event.handle, event.objectId) && !ran) {
			markFired();
		}
	}
}
