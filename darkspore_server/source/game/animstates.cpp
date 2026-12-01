
// Include
#include "animstates.h"

#include "utils/functions.h"

#include <algorithm>
#include <fstream>
#include <sstream>

// Game
namespace Game {
	AnimStates& AnimStates::Instance() {
		static AnimStates instance = [] {
			AnimStates states;
			states.Load("data/serverdata/animstate/states.tsv");
			return states;
		}();
		return instance;
	}

	AnimStates AnimStates::Parse(std::string_view text) {
		AnimStates states;
		size_t start = 0;
		while (start < text.size()) {
			size_t end = text.find('\n', start);
			if (end == std::string_view::npos) {
				end = text.size();
			}
			std::string_view line = text.substr(start, end - start);
			start = end + 1;
			if (!line.empty() && line.back() == '\r') {
				line.remove_suffix(1);
			}

			const size_t first = line.find('\t');
			const size_t second = first == std::string_view::npos ? first : line.find('\t', first + 1);
			if (first == 0 || second == std::string_view::npos || second + 1 >= line.size()) {
				continue;
			}
			const std::string name(line.substr(0, first));
			Flags flags;
			flags.interruptOthers = line.substr(first + 1, second - first - 1) == "1";
			flags.interruptSelf = line.substr(second + 1) == "1";
			states.mStates[utils::hash_id(name)] = flags;
		}
		return states;
	}

	bool AnimStates::Load(const std::string& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file) {
			return false;
		}
		std::stringstream content;
		content << file.rdbuf();
		*this = Parse(content.str());
		return !mStates.empty();
	}

	std::optional<AnimStates::Flags> AnimStates::Get(uint32_t state) const {
		const auto it = mStates.find(state);
		return it != mStates.end() ? std::optional<Flags>(it->second) : std::nullopt;
	}

	bool AnimStates::CanBeSentAgain(uint32_t state) const {
		const auto flags = Get(state);
		return flags && !flags->interruptOthers && !flags->interruptSelf;
	}

	void DeathAnimationResends::Add(uint32_t objectId, uint32_t state, uint64_t nowMs) {
		Forget(objectId);
		mEntries.push_back({ objectId, state, nowMs + intervalMs, nowMs + spanMs });
	}

	void DeathAnimationResends::Forget(uint32_t objectId) {
		std::erase_if(mEntries, [objectId](const Entry& entry) { return entry.objectId == objectId; });
	}
}
