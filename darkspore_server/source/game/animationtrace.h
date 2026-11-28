#ifndef _GAME_ANIMATIONTRACE_HEADER
#define _GAME_ANIMATIONTRACE_HEADER

// Include
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

// Game
namespace Game {
	// AnimationTrace
	// The ANIM lines of the trace. A hero's every send is a line, as before. An NPC's is a line when
	// its state changes or the send is an overlay, so a mob that sends one state over and over stays
	// one line; the next line counts the sends left out (repeats=K). An NPC's line names its noun.
	// A state is utils::hash_id of the animation's name, such as gen_aggro_sp_beam_in.
	class AnimationTrace {
		public:
			std::optional<std::string> Line(uint32_t id, std::string_view noun, bool hero, uint32_t state, bool overlay,
				float scale, uint32_t gate);

			// The object is gone.
			void Forget(uint32_t id);

		private:
			struct Traced {
				uint32_t state = 0;
				uint32_t repeats = 0;
			};

			std::unordered_map<uint32_t, Traced> mNpcs;
	};
}

#endif
