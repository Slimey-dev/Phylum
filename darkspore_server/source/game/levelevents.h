#ifndef _GAME_LEVELEVENTS_HEADER
#define _GAME_LEVELEVENTS_HEADER

// Include
#include "level.h"

#include <cstdint>
#include <string>
#include <vector>

// Game
namespace Game {
	// LevelEventCall
	// One listener's callback for a raised event: what the marker's object runs (CloseDoor,
	// ActivateHordeGateTeleporter, HordeSpawner_Register...).
	struct LevelEventCall {
		uint32_t markerId = 0;
		std::string callback;
	};

	// LevelEvents
	// The level's named events and the markers that listen for them (eventListenerDef, callbacks
	// registered by 0xa1d430). The client raises an event through 0x9bf5a0 with the trigger's
	// owner. A horde's markers all sit in its own markerset, so an event reaches only the
	// listeners of the markerset that raised it (INFERRED: one Horde markerset is loaded at a
	// time, so in 1-1 this changes nothing, but it keeps two hordes apart). Names match without
	// regard to case, as the client compares their hashes.
	class LevelEvents {
		public:
			// scope is the markerset the marker came from.
			void AddListener(const std::string& scope, uint32_t markerId, const EventListener& listener);

			// The calls an event makes in a scope, in the order the listeners were added.
			std::vector<LevelEventCall> Raise(const std::string& scope, const std::string& event) const;

			size_t Count() const;

		private:
			struct Listener {
				uint32_t scope = 0;
				uint32_t event = 0;
				uint32_t markerId = 0;
				std::string callback;
			};

			std::vector<Listener> mListeners;
	};
}

#endif
