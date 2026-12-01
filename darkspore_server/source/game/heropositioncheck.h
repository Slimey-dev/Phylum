#ifndef _GAME_HEROPOSITIONCHECK_HEADER
#define _GAME_HEROPOSITIONCHECK_HEADER

// Include
#include "predefined.h"
#include "herodrift.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <utility>

// Game
namespace Game {
	class Instance;

	// Judges each command stamp of a player's own hero against where the server has the hero
	// (docs/sync.md, DRIFT and DRIFTSUM): one DRIFT line per command, and once a minute a DRIFTSUM line
	// per hero. It changes nothing of the hero, so it runs with HERO_WALK on (the tracked walk against the
	// client) or off (the frozen stamp against the client), and gives the next play test both numbers.
	class HeroPositionCheck {
		public:
			explicit HeroPositionCheck(Instance& game);

			// Before the stamp is taken (Server::HandleActionCommand). type is the command's type, held its
			// held flag (+0x3c, 1 while a move is held down), stale whether its stamp is older than a teleport.
			// Gives what it judged.
			DriftResult Judge(const ObjectPtr& object, uint32_t type, uint32_t held, const glm::vec3& stamp, bool stale);
			// HERO_POSITION_ENFORCE: a stamp Judge flagged too fast or off the mesh is refused. The hero stays
			// where the server has it, and ObjectTeleport snaps the client's hero there (raising the input-sync
			// stamp, so the commands already on their way are stale). Gives whether it refused.
			bool Enforce(const ObjectPtr& object, const DriftResult& result);
			// A server move of the hero (a jump, a server walk, a swap or a deploy): the next stamp is not
			// judged. A teleport needs no call: it raises the hero's input-sync stamp, which Judge sees.
			void Excuse(uint32_t objectId);
			// The last stamp taken for the hero and when (the game's real clock, ms), if any.
			std::optional<std::pair<glm::vec3, uint64_t>> GetLastStamp(uint32_t objectId) const;
			// Each update: the DRIFTSUM lines once a minute.
			void Tick(uint64_t nowMs);

		private:
			struct Anchor {
				glm::vec3 stamp {};
				uint64_t atMs = 0;
				uint32_t inputSyncStamp = 0;
				bool excused = false;
			};

			Instance& mGame;
			std::unordered_map<uint32_t, Anchor> mAnchors;
			DriftSummary mSummary;
	};
}

#endif
