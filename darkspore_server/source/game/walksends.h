#ifndef _GAME_WALKSENDS_HEADER
#define _GAME_WALKSENDS_HEADER

// Include
#include <glm/glm.hpp>

#include <cstdint>
#include <optional>

// Game
namespace Game {
	// What an ObjectPlayerMove (0x91) tells a client about an NPC, as far as the send policy cares:
	// what kind of move it is, and for a turn which way.
	struct MoveCommand {
		uint32_t flags = 0;
		uint32_t targetId = 0;
		float stopDistance = 0;
		glm::vec3 facing {};
		glm::vec3 targetPosition {};
	};

	// Goal flags that walk: a move (0x001) or a follow (0x400), and not a push (0x008) or a stop (0x020).
	bool IsWalkFlags(uint32_t flags);

	// WalkSends
	// What the clients were last told about one NPC's movement, and when to tell them again
	// (docs/sync.md, send policy). The client's ObjectPlayerMove handler (0x5393d0) replaces the
	// whole command and resets the mover's re-path timer, and Darkspin's capture saw a mover stall
	// and fall 28 units behind under a stream of them. So a whole command goes once per walk, or when
	// its kind changes; after it only the partial goal moves (LocomotionDataUnreliableUpdate,
	// 0x539810), which the client walks every creature but its own hero toward each frame (0x9ea1a0).
	class WalkSends {
		public:
			// A partial goal goes out again once it moved this far, and no sooner than this after the
			// last one (Darkspin's coalescing, gameplay/npc_pursuit.go; the retail rate is not in the client).
			static constexpr float partialStep = 0.75f;
			static constexpr uint64_t partialMilliseconds = 250;
			// A turn of the same kind is not worth sending for less than this.
			static constexpr float turnRadians = 0.1f;

			enum class Turn { Send, Repeat, Later };

			// Whether a walk needs a whole command: none is under way on the server, or the clients were
			// last told something of another kind (flags, target or stop distance).
			bool NeedsCommand(const MoveCommand& command, bool walkUnderWay) const;
			// Whether a command that does not walk (a turn, a push) is worth sending. One that says what
			// was last sent is a Repeat. An implicit one (the update found it, nothing asked for it now) of
			// the same kind that turns less than turnRadians is a Repeat too, and one sooner than
			// partialMilliseconds after the last command waits (Later).
			Turn CheckTurn(const MoveCommand& command, bool asked, uint64_t nowMs) const;
			void CommandSent(const MoveCommand& command, uint64_t nowMs);

			// Whether the partial goal `point` should go out, for a walker that is at `walker` now: it
			// moved partialStep from the last one sent, or the walker is closing on that one (a slow
			// walker's client would stop there and wait), or it is the walk's end and differs from the
			// last one at all; at most every partialMilliseconds.
			bool ShouldSendPartial(const glm::vec3& point, const glm::vec3& walker, bool end, uint64_t nowMs) const;
			// Whether the clients have their partial goal somewhere else (not known counts as elsewhere).
			bool PartialDiffers(const glm::vec3& point) const;
			void PartialSent(const glm::vec3& point, uint64_t nowMs);

			// The last command sent walks, so its partial goal follows the server's walk.
			bool IsWalkCommand() const;
			const std::optional<MoveCommand>& GetLastCommand() const;
			const std::optional<glm::vec3>& GetLastPartial() const;

		private:
			std::optional<MoveCommand> mCommand;
			uint64_t mCommandMs = 0;
			std::optional<glm::vec3> mPartial;
			uint64_t mPartialMs = 0;
	};
}

#endif
