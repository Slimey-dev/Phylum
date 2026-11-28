
// Include
#include "notifyevent.h"

// Lua 5.1's own headers (its src has no lua.hpp; a system one would be another version).
extern "C" {
#include <lua.h>
}

#include <algorithm>
#include <cctype>
#include <string>

// Game
namespace Game {
	namespace {
		enum class Field {
			None,
			SimpleSwarmEffectId,
			ObjectFxIndex,
			Remove,
			HardStop,
			ForceAttach,
			Critical,
			Asset,
			ObjectId,
			SecondaryObjectId,
			AttackerId,
			Position,
			Facing,
			TargetPoint,
			TextValue,
			ClientEventId,
			ClientIgnoreFlags
		};

		// The field names of 0xf5a890, lower-cased. orientation (a cSPQuaternion) is left out: the
		// client's table case (0xa0f320) reads only 3- and 4-float vectors, not it, and no script sets it.
		// The loot fields are left out too; no script sets them.
		Field FieldFor(std::string key) {
			std::ranges::transform(key, key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			struct Name {
				std::string_view name;
				Field field;
			};
			static constexpr Name names[] = {
				{ "simpleswarmeffectid", Field::SimpleSwarmEffectId },
				{ "objectfxindex", Field::ObjectFxIndex },
				{ "bremove", Field::Remove },
				{ "bhardstop", Field::HardStop },
				{ "bforceattach", Field::ForceAttach },
				{ "bcritical", Field::Critical },
				{ "asset", Field::Asset },
				{ "objectid", Field::ObjectId },
				{ "secondaryobjectid", Field::SecondaryObjectId },
				{ "attackerid", Field::AttackerId },
				{ "position", Field::Position },
				{ "facing", Field::Facing },
				{ "targetpoint", Field::TargetPoint },
				{ "textvalue", Field::TextValue },
				{ "clienteventid", Field::ClientEventId },
				{ "clientignoreflags", Field::ClientIgnoreFlags },
			};
			for (const auto& [name, field] : names) {
				if (key == name) {
					return field;
				}
			}
			return Field::None;
		}

		// Ids and hashes run past 2^31, and a script's number is a double.
		uint32_t ToUnsigned(lua_Number value) {
			return value < 0 ? static_cast<uint32_t>(static_cast<int64_t>(value)) : static_cast<uint32_t>(static_cast<uint64_t>(value));
		}

		std::optional<uint32_t> ReadId(lua_State* L, int index, const NotifyReaders& readers) {
			if (lua_type(L, index) == LUA_TNUMBER) {
				return ToUnsigned(lua_tonumber(L, index));
			}
			if (readers.id) {
				return readers.id(L, index);
			}
			return std::nullopt;
		}

		// A plain list of three numbers, as the scripts give a point ({x, y, z}), or what the point reader
		// makes of anything else.
		std::optional<glm::vec3> ReadPoint(lua_State* L, int index, const NotifyReaders& readers) {
			if (lua_type(L, index) == LUA_TTABLE) {
				glm::vec3 point;
				for (int i = 0; i < 3; ++i) {
					lua_rawgeti(L, index, i + 1);
					const bool number = lua_type(L, -1) == LUA_TNUMBER;
					point[i] = static_cast<float>(lua_tonumber(L, -1));
					lua_pop(L, 1);
					if (!number) {
						return std::nullopt;
					}
				}
				return point;
			}
			if (readers.point) {
				return readers.point(L, index);
			}
			return std::nullopt;
		}
	}

	bool NotifyEvent::Sends() const {
		return asset != 0 || simpleSwarmEffectId != 0 || clientEventId != 0;
	}

	NotifyEvent ReadNotifyTable(lua_State* L, int index, const NotifyReaders& readers) {
		NotifyEvent event;
		if (lua_type(L, index) != LUA_TTABLE) {
			return event;
		}
		if (index < 0 && index > LUA_REGISTRYINDEX) {
			index = lua_gettop(L) + index + 1;
		}

		lua_pushnil(L);
		while (lua_next(L, index) != 0) {
			// lua_tostring would turn a number key into a string in place, which breaks lua_next.
			const Field field = lua_type(L, -2) == LUA_TSTRING ? FieldFor(lua_tostring(L, -2)) : Field::None;
			const int value = lua_gettop(L);
			const auto setId = [&](uint32_t& target) {
				if (const auto id = ReadId(L, value, readers)) {
					target = *id;
				}
			};
			const auto setPoint = [&](glm::vec3& target) {
				if (const auto point = ReadPoint(L, value, readers)) {
					target = *point;
				}
			};
			const auto number = [&]() -> std::optional<lua_Number> {
				return lua_type(L, value) == LUA_TNUMBER ? std::optional<lua_Number>(lua_tonumber(L, value)) : std::nullopt;
			};

			switch (field) {
				case Field::SimpleSwarmEffectId: setId(event.simpleSwarmEffectId); break;
				case Field::Asset: setId(event.asset); break;
				case Field::ObjectId: setId(event.objectId); break;
				case Field::SecondaryObjectId: setId(event.secondaryObjectId); break;
				case Field::AttackerId: setId(event.attackerId); break;
				case Field::ClientEventId: setId(event.clientEventId); break;
				case Field::Position: setPoint(event.position); break;
				case Field::Facing: setPoint(event.facing); break;
				case Field::TargetPoint: setPoint(event.targetPoint); break;
				case Field::ObjectFxIndex:
					if (const auto n = number()) {
						event.objectFxIndex = static_cast<uint8_t>(ToUnsigned(*n));
					}
					break;
				case Field::ClientIgnoreFlags:
					if (const auto n = number()) {
						event.clientIgnoreFlags = static_cast<uint8_t>(ToUnsigned(*n));
					}
					break;
				case Field::TextValue:
					if (const auto n = number()) {
						event.textValue = static_cast<int32_t>(*n);
					}
					break;
				case Field::Remove: event.remove = lua_toboolean(L, value) != 0; break;
				case Field::HardStop: event.hardStop = lua_toboolean(L, value) != 0; break;
				case Field::ForceAttach: event.forceAttach = lua_toboolean(L, value) != 0; break;
				case Field::Critical: event.critical = lua_toboolean(L, value) != 0; break;
				case Field::None: break;
			}
			lua_pop(L, 1);
		}
		return event;
	}
}
