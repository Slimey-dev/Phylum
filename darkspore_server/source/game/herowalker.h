#ifndef _GAME_HEROWALKER_HEADER
#define _GAME_HEROWALKER_HEADER

// Include
#include "predefined.h"
#include "herowalk.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

// Game
namespace Game {
	class Instance;

	// Walks each player's hero on the server between that player's commands, as its client walks it
	// (HeroWalkState, docs/sync.md "Hero walks"), behind HERO_WALK. Every start, stop and re-plan of a
	// player walk goes through here. It only ever touches walks the player started (WalkOrigin::Player):
	// a charge or fear the server gives the hero is ended only by its own stop paths. Nothing it does is
	// sent to the hero's own client: the walk is simulated only.
	//
	// With HERO_WALK off every method is a no-op except Rebase, which is then exactly what the server
	// always did: the hero placed on the command's stamp (SetPositionSimulated), and held there.
	class HeroWalker {
		public:
			explicit HeroWalker(Instance& game);

			// HERO_WALK, read live so a self-check can switch it.
			static bool Enabled();

			// Every non-stale command of the player's own hero: the hero stands on the stamp. A player walk
			// under way goes on from there (re-planned at once); an arrived one only moves the hero, unless
			// the stamp is short of where it ended (HeroWalkState::Rebase). A server walk goes on as before.
			void Rebase(const ObjectPtr& object, const glm::vec3& stamp);
			// A type 3 move to `goal`. Not stale: from the stamp (Rebase put the hero there). Stale: from the
			// server's position when the stamp is within heroStaleWalkReach of it, else no walk (INFERRED).
			void Walk(const ObjectPtr& object, const glm::vec3& goal, bool stale, const glm::vec3& stamp);
			// A request (types 7, 8, 9, 11) of the player's own hero, before any answer, hold, refusal or
			// duplicate drop: the walk ends at the stamp, goes on, or turns into a pursuit, as the client's own
			// prediction decides (PredictClientRequest, DecideRequestEffect): a request it refuses (cooldown,
			// mana, Silence) or finds out of range without shouldPursue leaves its walk alone; one in range
			// stops it unless the ability lets it walk and does not face a point; one out of range with
			// shouldPursue walks it after the target (HERO_PURSUIT_WALK). The range is the ability's at `rank`
			// (types 9 and 11: rank 1, 0x4e5b90), targetPoint the command's point (types 9 and 11: the target
			// object's position, 0x4e5b90). `busy`: the hero is busy on its client (the server's busy window),
			// which predicts the request only when that ends: nothing now, OnReleased then. `interaction` is kept
			// for the callers; a touch or a pickup is checked as any request. Writes HREQ while the hero walks.
			// `sync`: the request's sync byte; a request predicted in range (result 1) leaves it in the client's
			// in-range slot (+4) until an answer clears it (OnAnswer), which OnPursuit reads.
			void OnRequest(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, const glm::vec3& targetPoint,
				bool interaction, bool stale, const glm::vec3& stamp, bool busy = false, std::optional<uint8_t> sync = std::nullopt);
			// A held request the server now lets go (AnswerPendingIfReady): the client's hero got free and
			// predicts it now, from where the hero is (the server's walk has it there). INFERRED: that the
			// client's prediction of a request it held comes at about the time the server lets it go.
			void OnReleased(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, const glm::vec3& targetPoint,
				std::optional<uint8_t> sync = std::nullopt);
			// The server answered a request of the hero (type 1 accepted, type 2 refused). The client's in-range
			// slot (+4) is cleared by any type 1 and by a type 2 with its own sync (0x4d64d0 cases 1 and 2).
			void OnAnswer(uint32_t objectId, uint8_t sync, bool accepted);
			// The server answered a request of the hero "pursue" (reply 8). The client re-aims only when its
			// in-range slot (+4) is set, which 0x4d5a90 does only for a result 1 (0x4d64d0 case 8): then it walks
			// its hero after the target at once (0xa149c0, flags 0x41), re-planned every frame and not windowed
			// (0x9e8700), to both footprints plus the bare ranked range (+0x50, 0x9dddc0), until it sends the retry
			// on arrival (0x4d5f50), whose OnRequest ends the walk. When it predicted result 3 itself, its pursuit
			// to footprints + 0.9 x range goes on unchanged (HREQ when=reply8 effect=keep). HERO_PURSUIT_WALK; off,
			// the hero stays at the request's stamp, where OnRequest put it.
			void OnPursuit(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, std::optional<uint8_t> sync = std::nullopt);
			// A jump or slide of a player's hero starts from `from` (the server's walked position): HJUMP, the
			// gap to the hero's last stamp, for the play test (the client flies its hero from a landing the
			// server built from this spot).
			void TraceJumpStart(const ObjectPtr& object, std::string_view kind, const glm::vec3& from) const;
			// Ends a player walk, with the hero at `at` (a command's stamp), or where the walk has it by now
			// when none is given (a death, a swap, a beam-out: the server's own causes). Sends nothing; a
			// no-op without a player walk.
			void End(const ObjectPtr& object, std::string_view cause, std::optional<glm::vec3> at = std::nullopt);
			// HERO_MESH_MOVES. A walk the server gives a player's hero (a charge, a fear): its corners on the
			// mesh, on the hero's layer, from where the hero is toward `goal`, stopping `stop` short of it
			// (PlanWalk, StopShortOnPath). A goal off the hero's island ends at the island's closest spot, so a
			// charge's WaitForNearGoal ends there. Closed horde doors cut it a footprint short, as they cut the
			// hero's own walks (INFERRED, as there). Nothing (use the straight line) with the key off or no mesh.
			// With HERO_MOVE_REPLAN a goal with no target (targetId 0) is clamped to 15 m (0x9e8700), and
			// TrackServerMove keeps the walk going: after a target that walks away, and on past the window.
			// Without it the walk is planned once, as before. `trace`: write HNAV (the first plan).
			std::optional<std::vector<glm::vec3>> PlanServerMove(const ObjectPtr& object, const glm::vec3& goal, float stop,
				uint32_t targetId = 0, bool trace = true) const;
			// HERO_MOVE_REPLAN. The walk Instance::MoveObject just gave a player's hero toward `goal` (the move's
			// partial goal), stopping `stop` short, after `targetId` when the move has one: Update plans it again
			// as the client's mover does (ServerMoveTrack). `walks`: the move went somewhere; one that did not
			// forgets any walk tracked before. Works with HERO_WALK on or off.
			void TrackServerMove(const ObjectPtr& object, const glm::vec3& goal, float stop, uint32_t targetId, uint32_t goalFlags, bool walks);
			// HERO_MESH_MOVES. Where a slide or a knockback of a player's hero toward `target` comes down on
			// the mesh (LandOnMesh, 0xa15240), or nothing when no step back toward the hero finds mesh: then
			// no jump starts, as 0xa15240 returns false and sends no ObjectJump. The target with the key off,
			// for anything but a player's hero, or no mesh. (0xa15240 also clears the native server's own
			// mover command first, even when it fails; the hero's client hears nothing, so the walk the server
			// tracks for it goes on.)
			std::optional<glm::vec3> LandJump(const ObjectPtr& object, const glm::vec3& target) const;
			// Once per tick, after the NPC walkers: the re-plans that are due (the player walks', and the server
			// walks' TrackServerMove keeps).
			void Update(uint64_t nowMs);

			// Where the last plan of this hero's walk ended (for the Arrived rule and the traces).
			std::optional<glm::vec3> GetPlanEnd(uint32_t objectId) const;

		private:
			struct Walker {
				glm::vec3 planEnd {};
				WalkRoute route = WalkRoute::NoMesh;
				// The walk is not over at its plan's end: the window's edge, or a closed door it pushes against.
				bool windowed = false;
				bool planned = false;
				// A jump flew since the last tick on the ground: plan again once it lands.
				bool flew = false;
				// The locomotion's jump count at the last tick (counted: once one tick read it), so a jump that
				// starts and lands between two ticks, never seen in the air, is seen by the count.
				uint32_t jumps = 0;
				bool counted = false;
				// The last plan's window and cut, for HNAV.
				bool window = false;
				bool cut = false;
			};

			void Plan(const ObjectPtr& object, uint64_t nowMs);
			void UpdateServerMoves(uint64_t nowMs);
			// OnRequest and OnReleased. stamp: where the client's hero stands, none for where the walk has it.
			void OnClientPrediction(const ObjectPtr& object, uint32_t abilityId, int32_t rank, uint32_t targetId, const glm::vec3& targetPoint,
				std::optional<glm::vec3> stamp, bool busy, bool stale, std::string_view when, std::optional<uint8_t> sync);
			// A Follow toward the target from where the hero is, stopping `stop` from its centre, planned at once.
			void StartFollow(const ObjectPtr& object, uint32_t targetId, float stop);

			Instance& mGame;
			std::unordered_map<uint32_t, Walker> mWalkers;
			std::unordered_map<uint32_t, ServerMoveTrack> mServerMoves;
			// The client's in-range slot (+4, +8) per hero: the sync of a request it predicted in range, until
			// an answer clears it or its 3 s run out (0x4d5a90 sets +0x10 to now + 3000; 0x4d5250).
			struct InRangeSlot {
				uint8_t sync = 0;
				uint64_t untilMs = 0;
			};
			std::unordered_map<uint32_t, InRangeSlot> mInRange;
	};
}

#endif
