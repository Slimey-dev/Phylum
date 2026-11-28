#ifndef _GAME_NOTIFYEVENT_HEADER
#define _GAME_NOTIFYEVENT_HEADER

// Include
#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

struct lua_State;

// Game
namespace Game {
	// NotifyEvent
	// What a script's nEvent.Notify / NotifyPlayer table says, read as the client's own binding reads it
	// (Notify 0xa11560 and NotifyPlayer 0xa115d0 fill a ServerEvent, reflection type 0x8619ff24, with the
	// reader 0xa0f750). Each string key is hashed lower-cased (0xad9b60 mode 1, which folds A-Z through the
	// table at 0x118ab50) and matched to a field name of 0xf5a890, so objectID and objectId are one key.
	// Keys that name no field are skipped, as there (the facingX/Y/Z some scripts set).
	// The client takes no effect slot for it (it never writes the object's slots, as nGameObject.AddEffect
	// 0xa0b410 does), so objectFxIndex is 0 unless the table sets it.
	struct NotifyEvent {
		glm::vec3 position {};
		glm::vec3 facing {};
		glm::vec3 targetPoint {};

		uint32_t simpleSwarmEffectId = 0; // simpleSwarmEffectID, +0x04
		uint32_t asset = 0;               // asset (the ServerEventDef), +0x10
		uint32_t objectId = 0;            // +0x18
		uint32_t secondaryObjectId = 0;   // +0x1c
		uint32_t attackerId = 0;          // +0x20
		uint32_t clientEventId = 0;       // clientEventID, +0x5c

		int32_t textValue = 0;            // +0x58

		uint8_t objectFxIndex = 0;        // +0x08
		uint8_t clientIgnoreFlags = 0;    // +0x60

		bool remove = false;              // bRemove, +0x09
		bool hardStop = false;            // bHardStop, +0x0a
		bool forceAttach = false;         // bForceAttach, +0x0b
		bool critical = false;            // bCritical, +0x0c

		// 0xa11560 sends the event only when it has an asset, a swarm effect or a client event.
		bool Sends() const;
	};

	// The table's fields of a type the reader cannot read itself: an id or a point the server's bindings
	// hand scripts as userdata (an Object, a glm::vec3). The client reads ids from light userdata (0xa0f320
	// case 2); the server's scripts keep them as numbers, which the reader reads itself.
	struct NotifyReaders {
		std::function<std::optional<uint32_t>(lua_State*, int)> id;
		std::function<std::optional<glm::vec3>(lua_State*, int)> point;
	};

	// Reads the table at the stack index. The stack is as it was afterwards.
	NotifyEvent ReadNotifyTable(lua_State* L, int index, const NotifyReaders& readers = {});
}

#endif
