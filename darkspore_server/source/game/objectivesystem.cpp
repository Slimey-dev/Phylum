// Include
#include "objectivesystem.h"

#include "utils/functions.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

// Game
namespace Game {
	namespace {
		// A Lua number as the client's lua_tonumber then fistp gives it: rounded to the nearest,
		// halves to even. A number no int can hold gives the x87 "indefinite" value.
		int64_t Rounded(double value) {
			if (!std::isfinite(value) || std::fabs(value) > static_cast<double>(std::numeric_limits<int32_t>::max())) {
				return std::numeric_limits<int32_t>::min();
			}
			return static_cast<int64_t>(std::nearbyint(value));
		}

		// The client keeps the player as the low byte of the rounded number (0xa05e70: & 0xff).
		uint32_t PlayerByte(double player) {
			return static_cast<uint32_t>(Rounded(player)) & 0xFF;
		}

		// The slot stays a signed int: a negative one is out of range.
		bool SlotIndex(double slot, size_t count, size_t& index) {
			const auto rounded = Rounded(slot);
			if (rounded < 0 || rounded >= static_cast<int64_t>(count)) {
				return false;
			}
			index = static_cast<size_t>(rounded);
			return true;
		}
	}

	// ObjectiveSystem
	bool ObjectiveSystem::Define(ObjectiveDefinition definition) {
		const auto id = definition.id;
		return mDefinitions.try_emplace(id, std::move(definition)).second;
	}

	const ObjectiveDefinition* ObjectiveSystem::Find(uint32_t id) const {
		const auto it = mDefinitions.find(id);
		return it != mDefinitions.end() ? &it->second : nullptr;
	}

	const ObjectiveDefinition* ObjectiveSystem::FindByName(const std::string& name) const {
		return Find(utils::hash_id(name));
	}

	bool ObjectiveSystem::Start(uint32_t id) {
		if (!Find(id) || IsRunning(id) || mRunning.size() >= mostRunning) {
			return false;
		}

		auto& running = mRunning.emplace_back();
		running.id = id;
		running.record.id = id;
		return true;
	}

	bool ObjectiveSystem::IsRunning(uint32_t id) const {
		return FindRunning(id) != nullptr;
	}

	std::vector<uint32_t> ObjectiveSystem::GetRunning() const {
		std::vector<uint32_t> ids;
		ids.reserve(mRunning.size());
		for (const auto& running : mRunning) {
			ids.push_back(running.id);
		}
		return ids;
	}

	void ObjectiveSystem::Clear() {
		mRunning.clear();
		mEvents.clear();
	}

	bool ObjectiveSystem::WriteSlot(uint32_t id, double player, double slot, uint32_t bits) {
		auto* running = FindRunning(id);
		size_t index = 0;
		const auto playerByte = PlayerByte(player);
		if (!running || (playerByte >= players && playerByte != allPlayers) || !SlotIndex(slot, slots, index)) {
			return false;
		}

		const auto value = std::bit_cast<int32_t>(bits);
		if (playerByte == allPlayers) {
			for (auto& data : running->record.data) {
				data[index] = value;
			}
		} else {
			running->record.data[playerByte][index] = value;
		}
		return true;
	}

	uint32_t ObjectiveSystem::ReadSlot(uint32_t id, double player, double slot) const {
		const auto* running = FindRunning(id);
		size_t index = 0;
		auto playerByte = PlayerByte(player);
		if (playerByte == allPlayers) {
			playerByte = 0;
		}
		if (!running || playerByte >= players || !SlotIndex(slot, slots, index)) {
			return 0;
		}
		return std::bit_cast<uint32_t>(running->record.data[playerByte][index]);
	}

	bool ObjectiveSystem::SetInt(uint32_t id, double player, double slot, double value) {
		return WriteSlot(id, player, slot, static_cast<uint32_t>(static_cast<int32_t>(Rounded(value))));
	}

	int32_t ObjectiveSystem::GetInt(uint32_t id, double player, double slot) const {
		return std::bit_cast<int32_t>(ReadSlot(id, player, slot));
	}

	bool ObjectiveSystem::SetFloat(uint32_t id, double player, double slot, float value) {
		if (PlayerByte(player) >= players) {
			return false;
		}
		return WriteSlot(id, player, slot, std::bit_cast<uint32_t>(value));
	}

	float ObjectiveSystem::GetFloat(uint32_t id, double player, double slot) const {
		return std::bit_cast<float>(ReadSlot(id, player, slot));
	}

	bool ObjectiveSystem::SetGUID(uint32_t id, double player, double slot, uint32_t value) {
		return WriteSlot(id, player, slot, value);
	}

	uint32_t ObjectiveSystem::GetGUID(uint32_t id, double player, double slot) const {
		return ReadSlot(id, player, slot);
	}

	void ObjectiveSystem::SetState(uint32_t id, uint32_t player, ObjectiveStatus state) {
		if (auto* running = FindRunning(id); running && player < players) {
			running->record.state[player] = static_cast<uint8_t>(state);
		}
	}

	ObjectiveStatus ObjectiveSystem::GetState(uint32_t id, uint32_t player) const {
		const auto* running = FindRunning(id);
		if (!running || player >= players) {
			return ObjectiveStatus::InProgress;
		}
		return static_cast<ObjectiveStatus>(running->record.state[player]);
	}

	std::optional<ObjectiveRecord> ObjectiveSystem::GetRecord(uint32_t id) const {
		if (const auto* running = FindRunning(id)) {
			return running->record;
		}
		return std::nullopt;
	}

	std::vector<ObjectiveRecord> ObjectiveSystem::GetRecords() const {
		std::vector<ObjectiveRecord> records;
		records.reserve(mRunning.size());
		for (const auto& running : mRunning) {
			records.push_back(running.record);
		}
		return records;
	}

	std::optional<ObjectiveUpdate> ObjectiveSystem::MakeUpdate(uint32_t id, double player, bool show) const {
		const auto* running = FindRunning(id);
		const auto* definition = Find(id);
		const auto playerByte = PlayerByte(player);
		if (!running || !definition || (playerByte >= players && playerByte != allPlayers)) {
			return std::nullopt;
		}

		ObjectiveUpdate update;
		update.id = id;
		update.player = static_cast<uint8_t>(playerByte);
		update.state = static_cast<uint8_t>(ObjectiveStatus::InProgress);
		update.voiceover = show ? definition->progressVoiceOver : 0;
		update.show = show;
		update.data = running->record.data[playerByte == allPlayers ? 0 : playerByte];
		return update;
	}

	uint32_t ObjectiveSystem::CreateEvent(uint32_t type) {
		// 0 is no event: an id that came round again would hand a script someone else's event.
		if (mNextEventId == 0) {
			mNextEventId = 1;
		}
		const auto id = mNextEventId++;
		mEvents[id].type = type;
		return id;
	}

	bool ObjectiveSystem::DestroyEvent(uint32_t eventId) {
		return mEvents.erase(eventId) > 0;
	}

	bool ObjectiveSystem::HasEvent(uint32_t eventId) const {
		return FindEvent(eventId) != nullptr;
	}

	uint32_t ObjectiveSystem::GetEventType(uint32_t eventId) const {
		const auto* event = FindEvent(eventId);
		return event ? event->type : 0;
	}

	bool ObjectiveSystem::SetEventInt(uint32_t eventId, double slot, double value) {
		return SetEventGUID(eventId, slot, static_cast<uint32_t>(static_cast<int32_t>(Rounded(value))));
	}

	int32_t ObjectiveSystem::GetEventInt(uint32_t eventId, double slot) const {
		return std::bit_cast<int32_t>(GetEventGUID(eventId, slot));
	}

	bool ObjectiveSystem::SetEventFloat(uint32_t eventId, double slot, float value) {
		return SetEventGUID(eventId, slot, std::bit_cast<uint32_t>(value));
	}

	float ObjectiveSystem::GetEventFloat(uint32_t eventId, double slot) const {
		return std::bit_cast<float>(GetEventGUID(eventId, slot));
	}

	bool ObjectiveSystem::SetEventGUID(uint32_t eventId, double slot, uint32_t value) {
		auto* event = FindEvent(eventId);
		size_t index = 0;
		if (!event || !SlotIndex(slot, eventSlots, index)) {
			return false;
		}
		event->slots[index] = value;
		return true;
	}

	uint32_t ObjectiveSystem::GetEventGUID(uint32_t eventId, double slot) const {
		const auto* event = FindEvent(eventId);
		size_t index = 0;
		if (!event || !SlotIndex(slot, eventSlots, index)) {
			return 0;
		}
		return event->slots[index];
	}

	std::vector<uint32_t> ObjectiveSystem::GetHandlers(uint32_t eventType) const {
		std::vector<uint32_t> ids;
		for (const auto& running : mRunning) {
			const auto* definition = Find(running.id);
			if (definition && (definition->handledEvents & eventType) != 0) {
				ids.push_back(running.id);
			}
		}
		return ids;
	}

	ObjectiveSystem::Running* ObjectiveSystem::FindRunning(uint32_t id) {
		const auto it = std::find_if(mRunning.begin(), mRunning.end(), [id](const Running& running) { return running.id == id; });
		return it != mRunning.end() ? &*it : nullptr;
	}

	const ObjectiveSystem::Running* ObjectiveSystem::FindRunning(uint32_t id) const {
		const auto it = std::find_if(mRunning.begin(), mRunning.end(), [id](const Running& running) { return running.id == id; });
		return it != mRunning.end() ? &*it : nullptr;
	}

	ObjectiveSystem::Event* ObjectiveSystem::FindEvent(uint32_t eventId) {
		const auto it = mEvents.find(eventId);
		return it != mEvents.end() ? &it->second : nullptr;
	}

	const ObjectiveSystem::Event* ObjectiveSystem::FindEvent(uint32_t eventId) const {
		const auto it = mEvents.find(eventId);
		return it != mEvents.end() ? &it->second : nullptr;
	}

	ObjectiveChoice ChooseLevelObjectives(const std::vector<std::string>& levelList,
		const std::function<std::optional<std::string>(const std::string&)>& skipReason) {
		ObjectiveChoice choice;
		const auto consider = [&](const std::string& name) {
			if (choice.chosen.size() >= ObjectiveSystem::mostRunning) {
				return;
			}
			const bool listed = std::any_of(choice.chosen.begin(), choice.chosen.end(),
				[&name](const std::string& chosen) { return utils::string_iequals(chosen, name); });
			if (listed) {
				return;
			}
			if (auto reason = skipReason ? skipReason(name) : std::nullopt) {
				choice.skipped.emplace_back(name, std::move(*reason));
				return;
			}
			choice.chosen.push_back(name);
		};

		consider(finishLevelQuicklyName);
		for (const auto& name : levelList) {
			consider(name);
		}
		return choice;
	}
}
