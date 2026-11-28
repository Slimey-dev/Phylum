// Include
#include "levelevents.h"

#include "utils/functions.h"

// Game
namespace Game {
	void LevelEvents::AddListener(const std::string& scope, uint32_t markerId, const EventListener& listener) {
		if (listener.event.empty() || listener.callback.empty()) {
			return;
		}
		mListeners.push_back({ utils::hash_id(scope), utils::hash_id(listener.event), markerId, listener.callback });
	}

	std::vector<LevelEventCall> LevelEvents::Raise(const std::string& scope, const std::string& event) const {
		std::vector<LevelEventCall> calls;
		if (event.empty()) {
			return calls;
		}

		const uint32_t scopeId = utils::hash_id(scope);
		const uint32_t eventId = utils::hash_id(event);
		for (const auto& listener : mListeners) {
			if (listener.scope == scopeId && listener.event == eventId) {
				calls.push_back({ listener.markerId, listener.callback });
			}
		}
		return calls;
	}

	size_t LevelEvents::Count() const {
		return mListeners.size();
	}
}
