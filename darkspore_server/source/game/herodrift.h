#ifndef _GAME_HERODRIFT_HEADER
#define _GAME_HERODRIFT_HEADER

// Include
#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// Game
namespace Game {
	// How far a player's own command stamp is from where the server has the hero when it arrives, and
	// whether the stamp could be right at all (docs/sync.md, DRIFT). Log only: nothing here changes the
	// hero. Works with HERO_WALK on (the server's walk against the client's) and off (the frozen stamp
	// against the client's).
	enum class DriftFlag : uint8_t {
		Ok,
		// Further from the last anchor than the hero can walk in the time between.
		TooFast,
		// Further from the hero's mesh layer than any walk can take it.
		OffMesh,
		// A server move since the last anchor (a teleport, a jump, a server walk, a swap or a deploy):
		// not judged.
		Excused,
	};
	const char* DriftFlagName(DriftFlag flag);

	struct DriftInput {
		// Where the server has the hero as the command arrives (Locomotion::PositionNow).
		glm::vec3 tracked {};
		glm::vec3 stamp {};
		// The last stamp taken, and the milliseconds since; none for the first command of a hero.
		glm::vec3 previousAnchor {};
		uint64_t dtMs = 0;
		bool hasAnchor = false;
		// max(NonCombatSpeed, CombatSpeed) * max(1, 1 + MovementSpeedBuff): the fastest the hero walks.
		float maxSpeed = 0;
		// The stamp's sideways distance from the hero's layer, below 0 without a mesh.
		float offMesh = -1;
		bool excused = false;
	};

	struct DriftResult {
		// Across the ground (x, y): the stamps are at ground height and the mesh about 0.4 above, so a 3D
		// drift would carry that constant.
		float drift = 0;
		// The stamp's height against the server's.
		float dz = 0;
		DriftFlag flag = DriftFlag::Ok;
	};

	// INFERRED margins, with no false positive in the play tests of 2026-11-28 (play5, play6): the fastest
	// hero speed with 25 % slack plus 1.5 m, and 1 m off the mesh (the most seen was 0.16).
	constexpr float driftSpeedSlack = 1.25f;
	constexpr float driftDistanceSlack = 1.5f;
	constexpr float driftOffMeshLimit = 1.f;

	DriftResult JudgeStamp(const DriftInput& input);

	// HERO_POSITION_ENFORCE: whether a stamp so flagged is refused (too fast or off the mesh; an excused or
	// good one never is).
	bool ShouldRefuse(DriftFlag flag, bool enforce);

	// The DRIFT statistics of each hero, written once a minute (DRIFTSUM).
	class DriftSummary {
		public:
			static constexpr uint64_t periodMs = 60000;

			void Add(uint32_t objectId, const DriftResult& result);
			// A minute passed since the last lines (the first call starts the clock).
			bool Due(uint64_t nowMs);
			// One line per hero with commands since the last lines, then forgets them:
			// "object=<id> n=<count> median=<m> p90=<m> max=<m> over3=<n> fast=<n> offmesh=<n> excused=<n>".
			std::vector<std::string> TakeLines();

		private:
			struct Hero {
				std::vector<float> drifts;
				uint32_t fast = 0;
				uint32_t offMesh = 0;
				uint32_t excused = 0;
			};
			std::unordered_map<uint32_t, Hero> mHeroes;
			uint64_t mStartMs = 0;
	};
}

#endif
