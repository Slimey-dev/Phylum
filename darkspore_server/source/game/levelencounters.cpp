// Include
#include "levelencounters.h"

#include "aggrolist.h"
#include "aicontrol.h"
#include "captainaffixes.h"
#include "config.h"
#include "directortuning.h"
#include "directorspawner.h"
#include "enginemodifier.h"
#include "instance.h"
#include "lua.h"
#include "navigation.h"
#include "navmesh.h"
#include "noun.h"
#include "object.h"
#include "objectmanager.h"
#include "serverevent.h"

#include "utils/functions.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <iostream>

// Game
namespace Game {
	namespace {
		// The callbacks a marker's eventListenerDef names (registered by 0xa1d430).
		constexpr const char* closeDoor = "CloseDoor"; // 0xa649c0
		constexpr const char* openDoor = "OpenDoor"; // 0xa64990
		constexpr const char* activateGate = "ActivateHordeGateTeleporter"; // 0xa64ae0
		constexpr const char* deactivateGate = "DeactivateHordeGateTeleporter"; // 0xa64aa0
		constexpr const char* registerSpawner = "HordeSpawner_Register"; // server only, not in the exe

		// Trigger callbacks (registered by 0xa173a0).
		constexpr const char* hordeTriggerEnter = "HordeTrigger_OnEnterPlayer"; // 0x9facb0, a stub in the client
		constexpr const char* spawnBoss = "DirectorTrigger_SpawnBoss"; // 0x9facf0, a stub in the client
		constexpr const char* gateEnter = "HordeGateTeleporter_OnEnter"; // 0xa1cb20 -> 0xa1c670(0x1968eb10, 1)
		// The client's does nothing in client mode (0x9bcf80, simulator +0x1b); the server's requests the tunnel modifier.
		constexpr const char* tunnelEnter = "TunnelTeleporter_OnEnter"; // 0xa1c820

		// The modifier a gate requests on whatever enters it (GUID 0x1968eb10,
		// Modifiers/modifier_horde_gate_teleporter.lua).
		constexpr const char* gateModifier = "HordeGateTeleporter";
		// The one a tunnel requests (GUID 0x591ef6f8, Modifiers/modifier_tunnel_teleporter.lua).
		constexpr const char* tunnelModifier = "TunnelTeleporterModifier";

		// The graphics states the door callbacks set (0xa648d0 for a door without an interactable).
		constexpr const char* doorOpened = "door opened";
		constexpr const char* doorClosed = "door closed";

		// Spawn Aggro, as ActivateMinionSpawn gives it (0x9febc0): every deployed hero gets this much
		// threat on a new creature. INFERRED for hordes: in the walkthrough adds take the hero at once.
		constexpr float spawnAggro = 5.f;

		// Room for the widest body when looking for creatures near a gate.
		constexpr float largestBodyRadius = 15.f;

		constexpr uint8_t playerSlots = 4;

		bool Is(const std::string& name, const char* expected) {
			return utils::string_iequals(name, expected);
		}

		bool ListensFor(const Marker& marker, const char* callback) {
			return std::ranges::any_of(marker.GetEventListeners(), [callback](const EventListener& listener) {
				return Is(listener.callback, callback);
			});
		}

		// A marker's trigger volume as a level trigger the marker owns.
		LevelTriggerSpec SpecFor(const Marker& marker, const TriggerVolumeData& volume) {
			LevelTriggerSpec spec;
			spec.area = LevelTriggerArea(volume, marker.GetPosition(), marker.GetRotation());
			spec.activation = volume.GetActivationType();
			spec.dwellSeconds = volume.GetTimeToActivate();
			spec.onceOnly = volume.IsTriggerOnceOnly();
			spec.ownerId = marker.GetId();
			spec.enter = { volume.GetOnEnter(), volume.GetEvents().GetOnEnter(), volume.GetLuaCallbackOnEnter() };
			spec.exit = { volume.GetOnExit(), volume.GetEvents().GetOnExit(), volume.GetLuaCallbackOnExit() };
			return spec;
		}

	}

	// LevelEncounters
	LevelEncounters::LevelEncounters(Instance& game) : mGame(game) {}

	LevelEncounters::~LevelEncounters() = default;

	void LevelEncounters::AddMarkerset(const std::string& name, const Markerset& markerset) {
		for (const auto& marker : markerset.GetMarkers()) {
			const uint32_t id = marker->GetId();
			mMarkers[id] = marker;
			mScopes[id] = name;

			for (const auto& listener : marker->GetEventListeners()) {
				mEvents.AddListener(name, id, listener);
			}

			if ((ListensFor(*marker, openDoor) || ListensFor(*marker, closeDoor)) && std::ranges::find(mDoorMarkers, id) == mDoorMarkers.end()) {
				mDoorMarkers.push_back(id);
			}
			if (ListensFor(*marker, activateGate) && marker->GetTeleporterData()) {
				mGates[id] = Gate { id, marker->GetTeleporterData()->GetDestinationId(), 0 };
			}
			// A tunnel (TunnelTeleporter): a teleporter whose trigger is made with the level (deferTriggerCreation
			// false, unlike a gate's) and whose native callback is the tunnel's. 1-3 has four in its design set.
			if (const auto& teleporter = marker->GetTeleporterData(); teleporter && teleporter->GetTriggerVolumeData() &&
				!teleporter->DeferTriggerCreation() && Is(teleporter->GetTriggerVolumeData()->GetOnEnter(), tunnelEnter) &&
				!mTunnels.contains(id) && Config::GetBool(ConfigKey::CONFIG_LEVEL_TUNNELS)) {
				const auto spec = SpecFor(*marker, *teleporter->GetTriggerVolumeData());
				const uint32_t handle = mTriggers.Add(spec);
				mTunnels[id] = Tunnel { id, teleporter->GetDestinationId(), handle };
				mGame.GetLua().Trace(std::format("TUNNEL marker={} markerset={} trigger={} to={} activation={} once={}", id, name, handle,
					teleporter->GetDestinationId(), static_cast<uint32_t>(spec.activation), spec.onceOnly));
			}

			// A plain trigger zone (triggerComponent), such as 1-1's tutorial unlock. Made whether the
			// data marks it serverOnly or not: the server's own nTutorial_RandomUnlock sits on one that
			// is not. A zone whose Lua is the client's finds no function here and does nothing.
			if (const auto& zone = marker->GetTriggerComponent(); zone && !mZones.contains(id)) {
				const auto spec = SpecFor(*marker, *zone);
				const uint32_t handle = mTriggers.Add(spec);
				mZones.emplace(id, handle);
				mGame.GetLua().Trace(std::format("ZONE marker={} markerset={} trigger={} activation={} dwell={} once={} enter={}/{}/{}",
					id, name, handle, static_cast<uint32_t>(spec.activation), spec.dwellSeconds, spec.onceOnly,
					spec.enter.native, spec.enter.event, spec.enter.lua));
			}

			if (!IsEncounterMarker(*marker) || mEncounters.contains(id)) {
				continue;
			}

			const auto& spawnTrigger = *marker->GetSpawnTrigger();
			const auto spec = SpecFor(*marker, spawnTrigger.GetTriggerVolume());

			Encounter encounter;
			encounter.markerId = id;
			encounter.scope = name;
			encounter.isBoss = ClassifySpawnMarker(marker->GetNoun()) == DirectorSpawnKind::Boss;
			encounter.deathEvent = spawnTrigger.GetDeathEvent();
			encounter.trigger = mTriggers.Add(spec);
			encounter.state = std::make_unique<HordeEncounter>(HordeWavePlan {});

			mGame.GetLua().Trace(std::format("ENCOUNTER {} marker={} markerset={} trigger={} activation={} dwell={} once={} enter={}/{}/{}",
				encounter.isBoss ? "boss" : "horde", id, name, encounter.trigger, static_cast<uint32_t>(spec.activation),
				spec.dwellSeconds, spec.onceOnly, spec.enter.native, spec.enter.event, spec.enter.lua));
			mEncounters.emplace(id, std::move(encounter));
		}
	}

	void LevelEncounters::SetDirector(EncounterDirector director) {
		mDirector = std::move(director);
	}

	void LevelEncounters::CreateDoors() {
		if (mDoorsCreated) {
			return;
		}
		mDoorsCreated = true;

		for (const uint32_t markerId : mDoorMarkers) {
			const auto& marker = mMarkers[markerId];
			const auto object = mGame.GetObjectManager().Create(marker);
			if (!object) {
				mGame.GetLua().Trace(std::format("DOOR marker={} not created", markerId));
				continue;
			}

			// INFERRED: an open door lets heroes through, as OpenDoor leaves it (mbHasCollision 0).
			object->SetHasCollision(false);
			// Its default graphics state goes as SetObjectGfxState once the client has the door, the
			// message every death already sends, rather than as a field of its ObjectCreate.
			if (!marker->GetDefaultGfxState().empty()) {
				mAfterCreate.push_back({ object->GetId(), 0, false, utils::hash_id(marker->GetDefaultGfxState()) });
			}

			mDoors[markerId] = object->GetId();
			mGame.GetLua().Trace(std::format("DOOR marker={} object={} state={}", markerId, object->GetId(), marker->GetDefaultGfxState()));
		}
	}

	void LevelEncounters::Update() {
		const uint64_t now = mGame.GetTime();
		const float elapsed = mLastUpdate == 0 || now < mLastUpdate ? 0.f : static_cast<float>(now - mLastUpdate) / 1000.f;
		mLastUpdate = now;

		uint32_t players = 0;
		const auto occupants = GatherOccupants(players);
		for (const auto& event : mTriggers.Update(occupants, players, elapsed)) {
			mTriggers.Fire(event, *this);
		}

		for (auto& [_, encounter] : mEncounters) {
			UpdateEncounter(encounter, now);
		}

		SetUpCreated();
		UpdateDirectorState();
	}

	bool LevelEncounters::ActivateHordeSpawn(uint32_t triggerHandle) {
		const auto* spec = mTriggers.Get(triggerHandle);
		auto* encounter = spec ? FindEncounter(spec->ownerId) : nullptr;
		const bool started = encounter && StartEncounter(*encounter);
		mGame.GetLua().Trace(std::format("ACTIVATEHORDESPAWN trigger={} owner={} started={}", triggerHandle, spec ? spec->ownerId : 0, started));
		return started;
	}

	bool LevelEncounters::IsHordeActive() const {
		return mDirectorState.Get().hordeSpawned;
	}

	DirectorStateTracker& LevelEncounters::GetDirectorState() {
		return mDirectorState;
	}

	const DirectorStateTracker& LevelEncounters::GetDirectorState() const {
		return mDirectorState;
	}

	void LevelEncounters::RearmTrigger(uint32_t handle) {
		mTriggers.Rearm(handle);
	}

	const LevelTriggers& LevelEncounters::GetTriggers() const {
		return mTriggers;
	}

	uint32_t LevelEncounters::GetTriggerOf(uint32_t markerId) const {
		const auto it = mEncounters.find(markerId);
		return it != mEncounters.end() ? it->second.trigger : 0;
	}

	uint32_t LevelEncounters::GetZoneTriggerOf(uint32_t markerId) const {
		const auto it = mZones.find(markerId);
		return it != mZones.end() ? it->second : 0;
	}

	const HordeEncounter* LevelEncounters::GetEncounter(uint32_t markerId) const {
		const auto it = mEncounters.find(markerId);
		return it != mEncounters.end() ? it->second.state.get() : nullptr;
	}

	const std::map<uint32_t, uint32_t>& LevelEncounters::GetDoors() const {
		return mDoors;
	}

	std::vector<GroundBox> LevelEncounters::GetClosedDoorBoxes() const {
		std::vector<GroundBox> boxes;
		for (const auto& [_, objectId] : mDoors) {
			const auto object = mGame.GetObjectManager().Get(objectId);
			if (!object || !object->HasCollision() || !object->GetNoun() || !object->GetNoun()->GetSPBoundingBox()) {
				continue;
			}
			const auto& [low, high] = *object->GetNoun()->GetSPBoundingBox();
			const float scale = object->GetScale() > 0 ? object->GetScale() : 1.f;
			const auto& q = object->GetOrientation();
			const float yaw = std::atan2(2.f * (q.w * q.z + q.x * q.y), 1.f - 2.f * (q.y * q.y + q.z * q.z));
			const float c = std::cos(yaw);
			const float s = std::sin(yaw);
			// The box's own centre, turned with the door (the door noun's box is centred, but not every one is).
			const glm::vec2 middle = (glm::vec2(low.x, low.y) + glm::vec2(high.x, high.y)) * 0.5f * scale;
			GroundBox box;
			box.centre = object->GetPosition() + glm::vec3(middle.x * c - middle.y * s, middle.x * s + middle.y * c, 0.f);
			box.halfExtents = (glm::vec2(high.x, high.y) - glm::vec2(low.x, low.y)) * 0.5f * scale;
			box.yaw = yaw;
			boxes.push_back(box);
		}
		return boxes;
	}

	LevelEncounters::Summary LevelEncounters::Summarize() const {
		Summary summary;
		for (const auto& [marker, encounter] : mEncounters) {
			if (encounter.isBoss) {
				++summary.bosses;
				summary.bossMarker = marker;
				summary.bossLeader = encounter.leaderNoun;
				summary.bossStarted = encounter.state && encounter.state->IsStarted();
			} else {
				++summary.hordes;
				summary.hordeMarkers.push_back(marker);
			}
		}
		summary.gates = mGates.size();
		for (const auto& [marker, _] : mTunnels) {
			summary.tunnelMarkers.push_back(marker);
		}
		summary.zones = mZones.size();
		summary.doors = mDoors.size();
		return summary;
	}

	LevelEncounters::Parts LevelEncounters::CountParts(uint32_t encounterMarker) const {
		Parts parts;
		const auto scope = mScopes.find(encounterMarker);
		if (scope == mScopes.end()) {
			return parts;
		}
		const auto inScope = [this, &scope](uint32_t markerId) {
			const auto it = mScopes.find(markerId);
			return it != mScopes.end() && it->second == scope->second;
		};

		const uint32_t closed = utils::hash_id(doorClosed);
		const uint32_t opened = utils::hash_id(doorOpened);
		for (const auto& [markerId, objectId] : mDoors) {
			if (!inScope(markerId)) {
				continue;
			}
			++parts.doors;
			if (const auto door = mGame.GetObjectManager().Get(objectId)) {
				parts.doorsClosed += door->HasCollision() && door->GetGraphicsState() == closed ? 1 : 0;
				parts.doorsOpened += !door->HasCollision() && door->GetGraphicsState() == opened ? 1 : 0;
			}
		}
		for (const auto& [markerId, gate] : mGates) {
			if (inScope(markerId)) {
				++parts.gates;
				parts.gatesOn += gate.trigger != 0 ? 1 : 0;
			}
		}
		for (const auto& [markerId, marker] : mMarkers) {
			parts.spawners += inScope(markerId) && marker && ListensFor(*marker, registerSpawner) ? 1 : 0;
		}
		return parts;
	}

	std::optional<LevelEncounters::TunnelEnds> LevelEncounters::GetTunnel(uint32_t markerId) const {
		const auto tunnel = mTunnels.find(markerId);
		if (tunnel == mTunnels.end()) {
			return std::nullopt;
		}
		const auto from = mMarkers.find(tunnel->second.markerId);
		const auto to = mMarkers.find(tunnel->second.destinationId);
		if (from == mMarkers.end() || to == mMarkers.end() || !from->second || !to->second) {
			return std::nullopt;
		}
		return TunnelEnds { tunnel->second.trigger, from->second->GetPosition(), to->second->GetPosition() };
	}

std::optional<bool> LevelEncounters::CallNative(const std::string& name, uint32_t handle, uint32_t objectId) {
		const auto* spec = mTriggers.Get(handle);
		if (!spec) {
			return std::nullopt;
		}

		if (Is(name, hordeTriggerEnter) || Is(name, spawnBoss)) {
			// Both act for a player only, as the client's stubs check before doing nothing.
			const auto object = mGame.GetObjectManager().Get(objectId);
			auto* encounter = FindEncounter(spec->ownerId);
			if (!object || !object->IsPlayerControlled() || !encounter) {
				return false;
			}
			return StartEncounter(*encounter);
		}

		if (Is(name, gateEnter)) {
			return TeleportThroughGate(handle, objectId);
		}

		if (Is(name, tunnelEnter)) {
			return EnterTunnel(handle, objectId);
		}

		ReportOnce("LEVELTRIGGER no native callback " + name);
		return std::nullopt;
	}

	void LevelEncounters::RaiseEvent(const std::string& event, uint32_t handle, uint32_t) {
		const auto* spec = mTriggers.Get(handle);
		if (!spec) {
			return;
		}
		const uint32_t owner = spec->ownerId;
		const auto scope = mScopes.find(owner);
		Raise(scope != mScopes.end() ? scope->second : std::string(), event, owner);
	}

	bool LevelEncounters::CallLua(const std::string& name, uint32_t handle, uint32_t objectId) {
		// A dotted name, from the globals down ("nTutorial_SoloSupportUnlock.main").
		auto& lua = mGame.GetLua();
		sol::state_view state(lua.GetState());
		sol::object value = state.globals();
		size_t start = 0;
		while (start <= name.size() && value.is<sol::table>()) {
			const size_t dot = name.find('.', start);
			const auto part = name.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
			value = value.as<sol::table>()[part];
			if (dot == std::string::npos) {
				break;
			}
			start = dot + 1;
		}

		if (!value.is<sol::function>()) {
			ReportOnce("LEVELTRIGGER no Lua function " + name);
			return false;
		}

		lua.Trace(std::format("LEVELTRIGGER lua={} trigger={} object={}", name, handle, objectId));
		// As a script volume's callback (ScriptTriggerVolumes): on a thread of its own, so it may
		// wait. Its answer comes too late to count, and the tutorial scripts give none, so a job that
		// was started counts as the trigger's fire: a once-only zone runs its job once. Read from the
		// client (0xa15fb0), only a true answer spends the trigger, and the server did the same until
		// the play test of 2026-11-30: swapping heroes inside 1-1's unlock zone (each swap is a new
		// object entering) ran nTutorial_RandomUnlock three times in ten seconds and opened every squad
		// ability half a level early. INFERRED that the native server did not do that.
		lua.CallCoroutine<void>(nullptr, value.as<sol::function>(), handle, objectId);
		return true;
	}

	void LevelEncounters::Raise(const std::string& scope, const std::string& event, uint32_t sourceMarker) {
		const auto calls = mEvents.Raise(scope, event);
		mGame.GetLua().Trace(std::format("LEVELEVENT event=\"{}\" markerset={} from={} listeners={}", event, scope, sourceMarker, calls.size()));
		for (const auto& call : calls) {
			RunListener(call.markerId, call.callback, sourceMarker);
		}
	}

	void LevelEncounters::RunListener(uint32_t markerId, const std::string& callback, uint32_t sourceMarker) {
		if (Is(callback, closeDoor) || Is(callback, openDoor)) {
			SetDoor(markerId, Is(callback, closeDoor));
		} else if (Is(callback, activateGate)) {
			ActivateGate(markerId);
		} else if (Is(callback, deactivateGate)) {
			DeactivateGate(markerId);
		} else if (Is(callback, registerSpawner)) {
			// INFERRED: the spawner joins the encounter whose trigger raised the event.
			if (auto* encounter = FindEncounter(sourceMarker)) {
				encounter->state->AddSpawner(markerId);
			}
		} else {
			ReportOnce("LEVELEVENT no callback " + callback);
		}
	}

	void LevelEncounters::SetDoor(uint32_t markerId, bool closed) {
		const auto door = mDoors.find(markerId);
		const auto object = door != mDoors.end() ? mGame.GetObjectManager().Get(door->second) : nullptr;
		if (!object) {
			return;
		}

		// The state set now replaces the default one still waiting for the door's create.
		std::erase_if(mAfterCreate, [&object](const AfterCreate& pending) {
			return pending.objectId == object->GetId() && pending.gfxState != 0;
		});

		// 0xa648d0 / 0xa64930: mbHasCollision (+0x60), then the graphics state through 0xa1fec0,
		// whose 16 bytes {id, state, time} are SetObjectGfxState's (0xA6, INFERRED to be it). Both go once,
		// so reliably (RakNet::StateReliability): lost, the client's physics kept the heroes in the horde.
		object->SetHasCollision(closed);
		mGame.SendObjectUpdate(object, true);
		mGame.SendObjectGfxState(object, utils::hash_id(closed ? doorClosed : doorOpened));
		mGame.GetLua().Trace(std::format("DOOR marker={} object={} {}", markerId, object->GetId(), closed ? "closed" : "opened"));
	}

	void LevelEncounters::ActivateGate(uint32_t markerId) {
		const auto gate = mGates.find(markerId);
		const auto marker = mMarkers.find(markerId);
		if (gate == mGates.end() || marker == mMarkers.end() || gate->second.trigger != 0) {
			return;
		}

		// 0xa64ae0 makes the volume from the gate's teleporter definition, owned by the gate.
		const auto& teleporter = marker->second->GetTeleporterData();
		if (!teleporter || !teleporter->GetTriggerVolumeData()) {
			return;
		}
		const auto& volume = *teleporter->GetTriggerVolumeData();
		LevelTriggerSpec spec;
		spec.area = LevelTriggerArea(volume, marker->second->GetPosition(), marker->second->GetRotation());
		spec.activation = volume.GetActivationType();
		spec.dwellSeconds = volume.GetTimeToActivate();
		spec.onceOnly = volume.IsTriggerOnceOnly();
		spec.ownerId = markerId;
		spec.enter = { volume.GetOnEnter(), volume.GetEvents().GetOnEnter(), volume.GetLuaCallbackOnEnter() };
		spec.exit = { volume.GetOnExit(), volume.GetEvents().GetOnExit(), volume.GetLuaCallbackOnExit() };
		gate->second.trigger = mTriggers.Add(spec);
		mGame.GetLua().Trace(std::format("GATE marker={} trigger={} on", markerId, gate->second.trigger));
	}

	void LevelEncounters::DeactivateGate(uint32_t markerId) {
		const auto gate = mGates.find(markerId);
		if (gate == mGates.end() || gate->second.trigger == 0) {
			return;
		}
		mTriggers.Remove(gate->second.trigger);
		gate->second.trigger = 0;
		mGame.GetLua().Trace(std::format("GATE marker={} off", markerId));
	}

	bool LevelEncounters::TeleportThroughGate(uint32_t handle, uint32_t objectId) {
		const auto* spec = mTriggers.Get(handle);
		const auto gate = spec ? mGates.find(spec->ownerId) : mGates.end();
		const auto destination = gate != mGates.end() ? mMarkers.find(gate->second.destinationId) : mMarkers.end();
		if (gate == mGates.end() || destination == mMarkers.end()) {
			return false;
		}

		// 0xa1c670: the destination marker's position as the request's three float properties.
		const glm::vec3& to = destination->second->GetPosition();
		const uint32_t id = RequestEngineModifier(mGame.GetLua(), objectId, gateModifier, 1, { to.x, to.y, to.z });
		mGame.GetLua().Trace(std::format("GATE marker={} object={} to={:.1f},{:.1f},{:.1f} modifier={}", gate->first, objectId, to.x, to.y, to.z, id));
		return true;
	}

	bool LevelEncounters::EnterTunnel(uint32_t handle, uint32_t objectId) {
		const auto* spec = mTriggers.Get(handle);
		const auto tunnel = spec ? mTunnels.find(spec->ownerId) : mTunnels.end();
		const auto object = mGame.GetObjectManager().Get(objectId);
		// 0xa1c864 / 0xa1c871: a player's object only (0x9e4970, then 0x9e4ac0; INFERRED that the second is a
		// player's too). A mob in the box is not taken.
		if (tunnel == mTunnels.end() || !object || !object->IsPlayerControlled()) {
			return false;
		}
		const auto from = mMarkers.find(tunnel->second.markerId);
		const auto to = mMarkers.find(tunnel->second.destinationId);
		if (from == mMarkers.end() || to == mMarkers.end() || !from->second || !to->second) {
			ReportOnce(std::format("TUNNEL marker={} has no destination marker {}", tunnel->first, tunnel->second.destinationId));
			return false;
		}

		// 0xa1c8c1-0xa1c98b: the far end's x, y, z, the tunnel's own, then the facing of each (the object's
		// rotation about z, +0x30, in degrees, times 2 pi / 360). The script walks the hero to the tunnel, 6 m on
		// along its facing, teleports it to the far end and walks it 6 m out along that end's facing.
		const glm::vec3& at = from->second->GetPosition();
		const glm::vec3& out = to->second->GetPosition();
		const std::vector<float> properties { out.x, out.y, out.z, at.x, at.y, at.z, glm::radians(from->second->GetRotation().z),
			glm::radians(to->second->GetRotation().z) };
		const uint32_t id = RequestEngineModifier(mGame.GetLua(), objectId, tunnelModifier, 1, properties);
		mGame.GetLua().Trace(std::format("TUNNEL marker={} object={} to={:.1f},{:.1f},{:.1f} modifier={}", tunnel->first, objectId, out.x, out.y,
			out.z, id));
		return id != 0;
	}

	bool LevelEncounters::StartEncounter(Encounter& encounter) {
		auto& state = *encounter.state;
		if (state.IsStarted()) {
			return false;
		}

		const auto& marker = mMarkers[encounter.markerId];
		const auto& spawnTrigger = *marker->GetSpawnTrigger();
		const auto plan = PlanHordeWaves(spawnTrigger.GetWaveOverride(), spawnTrigger.GetChallengeOverride(),
			DirectorTuning::Game().GetHordeWaves(mDirector.difficulty));

		EncounterLeader timing = EncounterLeader::None;
		if (encounter.isBoss && mDirector.random) {
			// One roll for the level's own kind of final fight, the other only when that has nothing.
			const bool bossLevel = IsBossDifficulty(mDirector.difficulty);
			const auto pickBoss = [this] { return PickBoss(mDirector.levelBosses, mDirector.planetBosses, mDirector.difficulty, *mDirector.random); };
			const auto pickCaptain = [this] { return PickCaptain(mDirector.captains, mDirector.difficulty, *mDirector.random); };
			encounter.leaderNoun = bossLevel ? pickBoss() : pickCaptain();
			if (encounter.leaderNoun == 0) {
				encounter.leaderNoun = bossLevel ? pickCaptain() : pickBoss();
			}
			// The prepared leader wins, so the leader spawned is the one the vote preloaded (0x501b80 empties
			// the client's preload set at the last level's end). INFERRED: that the client would mishandle
			// a leader it did not preload is not shown; the override only keeps the two equal.
			if (mDirector.preparedLeader != 0 && mDirector.preparedLeader != encounter.leaderNoun) {
				const auto rolled = NounDatabase::Instance().Get(encounter.leaderNoun);
				const auto prepared = NounDatabase::Instance().Get(mDirector.preparedLeader);
				mGame.GetLua().Trace(std::format("HORDE leader override rolled={} prepared={}", rolled ? rolled->GetName() : "-",
					prepared ? prepared->GetName() : "-"));
				encounter.leaderNoun = mDirector.preparedLeader;
			}

			const auto noun = NounDatabase::Instance().Get(encounter.leaderNoun);
			const auto& npcClass = noun ? noun->GetNonPlayerClassData() : nullptr;
			timing = npcClass && npcClass->GetType() == NpcType::Boss ? EncounterLeader::AtStart : EncounterLeader::WithLastWave;
		}

		state.Configure(plan, timing);
		state.Start(mGame.GetTime());
		if (encounter.isBoss) {
			// INFERRED for 1-1: the beam-out HUD the walkthrough shows 2 s after the last kill is the
			// mbBossHorde delay (0x4e2740), not the 11 s one.
			mDirectorState.SetBossHorde(true);
		}

		const auto leader = NounDatabase::Instance().Get(encounter.leaderNoun);
		mGame.GetLua().Trace(std::format("HORDE start marker={} boss={} waves={} budget={} spawners={} leader={}",
			encounter.markerId, encounter.isBoss, plan.waves, plan.budget, state.GetSpawners().size(), leader ? leader->GetName() : "-"));
		return true;
	}

	void LevelEncounters::UpdateEncounter(Encounter& encounter, uint64_t now) {
		auto& state = *encounter.state;
		if (!state.IsActive()) {
			return;
		}

		const auto step = state.Update(now, [this](uint32_t id) { return IsGone(id); });
		if (step.incoming) {
			ClientEvent incoming;
			incoming.SetEventId(ClientEventID::HordeIncoming);
			mGame.SendServerEvent(incoming);
			mGame.GetLua().Trace(std::format("HORDE incoming marker={} wave={}", encounter.markerId, state.GetWave()));
		}
		if (step.spawnWave > 0) {
			SpawnWave(encounter);
		}
		if (step.spawnLeader) {
			SpawnLeader(encounter);
		}
		if (step.done) {
			FinishEncounter(encounter);
		}
	}

	void LevelEncounters::SpawnWave(Encounter& encounter) {
		auto& state = *encounter.state;
		const auto& trigger = mMarkers[encounter.markerId];

		// INFERRED: one group per wave, spread over the registered spawners as a spike set spreads
		// its group over its points. Without spawners the wave comes at the trigger.
		std::vector<glm::vec3> points;
		for (const uint32_t spawner : state.GetSpawners()) {
			if (const auto marker = mMarkers.find(spawner); marker != mMarkers.end()) {
				points.push_back(marker->second->GetPosition());
			}
		}
		if (points.empty()) {
			points.push_back(trigger->GetPosition());
		}

		std::vector<uint32_t> nouns;
		if (mDirector.pool && mDirector.random) {
			nouns = BuildHordeGroup(*mDirector.pool, directorLevelSection, state.GetPlan().budget, mDirector.difficulty,
				*mDirector.random, mDirector.assetMinions);
		}

		// Each member clear of the live creatures and of the wave's earlier ones (HordeSpawn): with more
		// members than spawners two share a point, 2 m of scatter apart at most.
		const auto* mesh = mGame.GetNavMesh();
		std::vector<SpawnFootprint> wave;
		for (size_t i = 0; i < nouns.size(); ++i) {
			const auto data = NounDatabase::Instance().Get(nouns[i]);
			const float radius = data ? Object::GetNounFootprintRadius(*data) : 0.f;
			const uint32_t layer = mesh ? mesh->LayerForRadius(radius) : 0;
			const auto position = HordeSpawn(mesh, layer, points[i % points.size()], directorSpawnScatter,
				[this] { return mDirector.random->Unit(); },
				[this, radius, &wave](const glm::vec3& at) { return mGame.SpawnRoom(at, radius, wave); });
			wave.push_back({ position, radius });

			const auto object = mGame.SpawnCreature(nouns[i], position, glm::quat(1.f, 0.f, 0.f, 0.f));
			if (!object) {
				continue;
			}
			state.AddMember(object->GetId());
			mAfterCreate.push_back({ object->GetId(), encounter.markerId, false });
			mGame.GetLua().Trace(std::format("HORDE wave={} marker={} object={} noun={}", state.GetWave(), encounter.markerId,
				object->GetId(), object->GetNoun() ? object->GetNoun()->GetName() : "-"));
		}
		mGame.GetLua().Trace(std::format("HORDE wave={} of {} marker={} members={} points={}", state.GetWave(), state.GetPlan().waves,
			encounter.markerId, nouns.size(), points.size()));
	}

	void LevelEncounters::SpawnLeader(Encounter& encounter) {
		auto& state = *encounter.state;
		const auto& marker = mMarkers[encounter.markerId];
		const auto object = encounter.leaderNoun ? mGame.SpawnCreature(encounter.leaderNoun, marker->GetPosition(), marker->GetOrientation()) : nullptr;
		state.SetLeader(object ? object->GetId() : 0);
		if (object) {
			mAfterCreate.push_back({ object->GetId(), encounter.markerId, true });
		}
		mGame.GetLua().Trace(std::format("BOSS spawn marker={} object={} noun={}", encounter.markerId, object ? object->GetId() : 0,
			object && object->GetNoun() ? object->GetNoun()->GetName() : "-"));
	}

	void LevelEncounters::FinishEncounter(Encounter& encounter) {
		ClientEvent defeated;
		defeated.SetEventId(ClientEventID::HordeDefeated);
		mGame.SendServerEvent(defeated);
		mGame.GetLua().Trace(std::format("HORDE done marker={} boss={}", encounter.markerId, encounter.isBoss));

		if (!encounter.deathEvent.empty()) {
			Raise(encounter.scope, encounter.deathEvent, encounter.markerId);
		}

		// The boss-complete flag is the level's end's (BossState): the instance sets it on this
		// tracker, so IsBossDead, BossDead and DirectorState agree.
		if (encounter.isBoss) {
			mGame.OnBossDefeated(encounter.state->GetLeader());
		}
	}

	void LevelEncounters::SetUpCreated() {
		std::erase_if(mAfterCreate, [this](const AfterCreate& pending) {
			const auto object = mGame.GetObjectManager().Get(pending.objectId);
			if (!object || object->IsMarkedForDeletion()) {
				return true;
			}
			if (!object->IsCreated()) {
				return false;
			}

			if (pending.gfxState != 0) {
				mGame.SendObjectGfxState(object, pending.gfxState);
				return true;
			}

			// Spawn Aggro (0x9febc0), for a brain that reads it (AI_MOBS).
			if (auto* ai = object->GetAI(); ai && RunsGambits(*object) && !IsHeroSummon(*object)) {
				for (const auto& hero : DeployedHeroes()) {
					ai->AddAggro(hero->GetId(), spawnAggro, AggroFlags::Perceived, "SpawnAggro");
				}
			}

			if (pending.leader) {
				const auto& noun = object->GetNoun();
				const auto& npcClass = noun ? noun->GetNonPlayerClassData() : nullptr;
				const bool captain = npcClass && CaptainAffixes::IsCaptain(*npcClass);
				if (captain) {
					CaptainAffixes(mGame.GetLua()).StartCaptain(*object);
					mDirectorState.SetCaptainSpawned(true);
				} else {
					mDirectorState.SetBossSpawned(true);
				}
				// After its ObjectCreate: the client maps the id to its own object, an unknown one to 0.
				mDirectorState.SetBossId(object->GetId());
			}
			return true;
		});
	}

	void LevelEncounters::UpdateDirectorState() {
		bool active = false;
		int32_t waves = 0;
		for (const auto& [_, encounter] : mEncounters) {
			active = active || encounter.state->IsActive();
			waves += encounter.state->HasWaveRunning() ? 1 : 0;
		}
		mDirectorState.SetHordeSpawned(active);
		mDirectorState.SetActiveHordeWaves(waves);
	}

	std::vector<ObjectPtr> LevelEncounters::DeployedHeroes() const {
		// A player's object in the world, as the client's test (0x9e4970, object + 0x5c), alive. The
		// heroes waiting in the squad stand hidden at the spawn and are not in the world.
		std::vector<ObjectPtr> heroes;
		for (const auto& object : mGame.GetObjectManager().GetActiveObjects()) {
			if (object->IsPlayerControlled() && object->GetPlayerIndex() < playerSlots && !object->IsInSquadReserve() &&
				!object->IsMarkedForDeletion() && object->GetHealth() > 0.f) {
				heroes.push_back(object);
			}
		}
		return heroes;
	}

	std::vector<TriggerOccupant> LevelEncounters::GatherOccupants(uint32_t& players) const {
		std::vector<TriggerOccupant> occupants;
		std::set<uint8_t> slots;
		for (const auto& hero : DeployedHeroes()) {
			slots.insert(hero->GetPlayerIndex());
			occupants.push_back({ hero->GetId(), hero->GetPosition(), hero->GetBodyRadius(), hero->GetPlayerIndex() });
		}
		// INFERRED: the players AllPlayers waits for are those with a living hero in the world.
		players = static_cast<uint32_t>(slots.size());

		// A gate takes any object (activation 0): the creatures near it too. INFERRED: only
		// creatures, as the client's physics phantom reports bodies.
		for (const auto& [_, gate] : mGates) {
			const auto* spec = gate.trigger ? mTriggers.Get(gate.trigger) : nullptr;
			if (!spec) {
				continue;
			}
			const BoundingSphere area(spec->area.GetCenter(), spec->area.GetReach() + largestBodyRadius);
			for (const auto& object : mGame.GetObjectManager().GetObjectsInRadius(area, {})) {
				if (object->IsTrigger() || object->IsPlayerControlled() || !object->IsCreature() ||
					object->IsMarkedForDeletion() || object->GetHealth() <= 0.f) {
					continue;
				}
				const uint32_t id = object->GetId();
				if (std::ranges::none_of(occupants, [id](const TriggerOccupant& occupant) { return occupant.id == id; })) {
					occupants.push_back({ id, object->GetPosition(), object->GetBodyRadius(), -1 });
				}
			}
		}
		return occupants;
	}

	bool LevelEncounters::IsGone(uint32_t objectId) const {
		const auto object = mGame.GetObjectManager().Get(objectId);
		return !object || object->IsMarkedForDeletion() || object->GetHealth() <= 0.f;
	}

	LevelEncounters::Encounter* LevelEncounters::FindEncounter(uint32_t markerId) {
		const auto it = mEncounters.find(markerId);
		return it != mEncounters.end() ? &it->second : nullptr;
	}

	void LevelEncounters::ReportOnce(const std::string& line) {
		if (mReported.insert(line).second) {
			mGame.GetLua().Trace(line);
			std::cout << "Encounters: " << line << std::endl;
		}
	}
}
