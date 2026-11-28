
// Include
#include "animationtrace.h"

// Game
namespace Game {
	// AnimationTrace
	std::optional<std::string> AnimationTrace::Line(uint32_t id, std::string_view noun, bool hero, uint32_t state,
		bool overlay, float scale, uint32_t gate) {
		const std::string tail = "state=" + std::to_string(state) + " overlay=" + std::to_string(overlay) +
			" scale=" + std::to_string(scale) + " gate=" + std::to_string(gate);
		if (hero) {
			return "ANIM object=" + std::to_string(id) + " " + tail;
		}

		std::string line = "ANIM object=" + std::to_string(id) + " noun=" + std::string(noun) + " " + tail;
		if (overlay) {
			return line;
		}

		const auto [it, first] = mNpcs.try_emplace(id);
		auto& traced = it->second;
		if (!first && traced.state == state) {
			++traced.repeats;
			return std::nullopt;
		}
		if (traced.repeats > 0) {
			line += " repeats=" + std::to_string(traced.repeats);
		}
		traced = { state, 0 };
		return line;
	}

	void AnimationTrace::Forget(uint32_t id) {
		mNpcs.erase(id);
	}
}
