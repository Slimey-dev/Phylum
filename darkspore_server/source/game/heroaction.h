#ifndef _GAME_HEROACTION_HEADER
#define _GAME_HEROACTION_HEADER

// Include
#include <array>
#include <cstdint>
#include <optional>

// Game
// What the server answers a player's ability request with, so that the client's prediction of its own
// hero and the server's cast agree (docs/sync.md, hero actions). The client predicts an admitted request
// at once (0x4df740 -> 0x4e5b90 -> 0x4d5a90): it plays nAbility.GetWarmupData_New(..., step) at the
// attack-speed time scale and keeps the request pending until the server answers (ActionCommandResponse,
// 0x537d90 -> 0x4d64d0). Addresses are virtual addresses in Darkspore.exe 5.3.0.103.
namespace Game::HeroAction {
	// nAbilityAnimationSelection (GlobalDefinitions.lua): how an animationSequence picks its entry.
	enum class Selection : int32_t {
		Sequence = 0,
		Random = 1,
		Rank = 2
	};

	// An ability's animationSequence as global.lua's GetAnimSequenceType and GetNumAnims give it to the
	// engine (0x9dda70, 0x9dd8e0): an ability without one reads as Sequence with one entry.
	struct Sequence {
		Selection selection = Selection::Sequence;
		uint32_t count = 1;
	};

	// userData -1 in a reply leaves the client's step alone (0x4dee10 skips it).
	constexpr uint32_t keepStep = 0xFFFFFFFF;

	struct Step {
		// The entry the server's cast plays (nAbility.GetAnimationSequenceIndex). None: the client predicts
		// no entry for it, and the server picks as it does for anyone else's cast.
		std::optional<uint32_t> play;
		// The reply's userData (+0x34): the step the client predicts its next request with (0x4dee10 sets
		// 0x1438b1c, which 0x4def10 sends and 0x4d5a90 predicts with).
		uint32_t next = keepStep;
	};

	// A player's request that a cast answers: the step it plays and the request's sync byte (the native
	// instance's +0x15c and +0x138), handed to the script's cast (nAbility.BeginCast).
	struct CastRequest {
		std::optional<uint32_t> step;
		uint8_t sync = 0;
	};

	// The step of a player's request, as Darkspore.exe 0x9de510 picks it, with the step the client
	// predicted (the command's userData) in place of the agent's counter (agent+0x9c): an ability that is
	// neither basic nor Random selected has none (-1); Sequence plays the step and replies the one after
	// it, wrapping at the count; Random replies a random one (randomPick, any number); Rank leaves the step
	// alone. A step past the count plays entry 0 (INFERRED: the native counter never is, the client's
	// global can be after a swap to a hero with fewer swings).
	Step ChooseStep(const Sequence& sequence, bool basic, uint32_t userData, uint32_t randomPick);

	// 1 + AttackSpeedScale (attribute 23), never below 0.1, as the client and the native server apply it to
	// a basic: times are divided by it (0x4d5a90 predicts at 1 / it, 0x9e0ae0 scales the commit), and
	// animations play faster by it.
	float AttackSpeedFactor(float attackSpeedScale);

	// The rate a basic cast's animation carries in SetAnimationState: the attack-speed factor, not below 0
	// (native PlayAnimationSequence 0xa66a50 and nGameObject.SetAnimationState 0xa01670 inside an ability
	// send 1 / (1 / factor), which the client plays as a rate: its handler 0x53a1f0 calls 0x4f3f20 with
	// mode 0, its own prediction with mode 1 and 1 / factor). 1 for anything that is not a basic.
	float AnimationRate(bool basic, float attackSpeedScale);

	// A step's times in seconds, before attack speed: the first hit, and when it lets go of the hero.
	struct StepTiming {
		float hit = 0;
		float release = 0;
	};

	// Milliseconds of `seconds` for this cast, as 0x9e0ae0 works out the commit: rounded to milliseconds,
	// then divided by the attack-speed factor for a basic.
	uint64_t CastMilliseconds(float seconds, bool basic, float attackSpeedScale);

	// The times a type-1 reply carries (0x4d64d0 case 1):
	//   start (+0x10, the action's start, +0x20 in the client's action state);
	//   commit (+0x18, +0x28: the end of the busy window, 0x4d52c0 and 0x4de940, until which the client
	//   defers moves and further requests): start + the step's release, scaled for a basic, as native
	//   0x9e0ae0 sends it (nAbility.GetTimeToRelease 0x9de410). An ability with no release time has none.
	//   A channel frees the client sooner (FreeAt).
	//   cooldownEnd (+0x20, with the start the client's cooldown entry 0x4d5080): when the server will take
	//   the ability again. A cast paid at its start: start + its cooldown. A manual one (nCooldownType
	//   Manual, paid at its hit by PayCooldownAndMana): start + the hit + its cooldown. The native server
	//   sent the start for a manual one and the cooldown once paid (0x9e0ae0 when the definition's +0x19c
	//   is 2); the server sends that update too (CooldownUpdate at the hit), which then replaces this one.
	//   A request's cast that ends without paying sends one with the cooldown it really has (none), or the
	//   client would keep this one and refuse clicks (Instance::EndUnpaidRequest).
	struct ReplyTimes {
		uint64_t start = 0;
		uint64_t commit = 0;
		uint64_t cooldownEnd = 0;
	};
	ReplyTimes MakeReplyTimes(uint64_t start, const StepTiming& timing, bool basic, float attackSpeedScale, bool manual, uint32_t cooldownMs);

	// When the client counts its hero free of an accepted action again (0x4de910 with 0x4de940 and
	// 0x4dec20 in 0x4df1f0, 0x4df140 and 0x4df380): at the commit, when 0x4d52c0 drops the action; for a
	// channelled ability (the definition's channelled, +0x154) once its minimumChannelTimeMs (+0x158,
	// default 1500, field table 0xf895d0) has passed since the start, if that is sooner. From then on the
	// client predicts a basic and takes a move at once, while the channel's own commit is still ahead.
	// minimumChannelMs: none for an ability that is not channelled.
	uint64_t FreeAt(const ReplyTimes& times, std::optional<uint32_t> minimumChannelMs);

	// The last request the server accepted from a player, until the client counts its hero free (end,
	// FreeAt) or the cast lets go of the hero (a type-4 release). The client holds its next request until
	// then (0x4df1f0 sends a basic up to 250 ms early, an active up to 1 s, 0x4df380 a squad ability at
	// once, and predicts each only once the window is over), so the server holds them that long as well:
	// answered sooner, a request would start a cast the client had not predicted and cut the swing still
	// playing there. commit: the reply's commit, for the trace.
	struct BusyWindow {
		uint32_t objectId = 0;
		uint8_t sync = 0;
		uint64_t end = 0;
		uint64_t commit = 0;
	};
	bool IsBusy(const std::optional<BusyWindow>& window, uint32_t objectId, uint64_t nowMs);

	// A type 7 with the sync byte of the request the window is for is that request again, not a new one:
	// the client's own pursuit sends it once it reaches the target (0x4d60a0 -> 0x4d5f50 -> 0x4d53c0:
	// the pursued request's sync from +0x38, target 0, rank 0, the index of the first slot 0x4d50e0 finds
	// the ability in, so 4 for the hero's own squad ability). It goes before the client has the type-1
	// answer, whose case 1 (0x4d64d0) then clears both that pursuit and its prediction. Answered again it
	// would cast twice; refused (a type 2) it named a request the client no longer waits on, or, with
	// the index 4 the server maps to no ability, refused it outright. The sync byte is new for each new
	// request (0x4dfbe0), so within a window it names only the one request.
	bool IsResendOfAccepted(const std::optional<BusyWindow>& window, uint32_t objectId, uint8_t sync, uint64_t nowMs);

	// The type-1 reply's 0x38 bytes after the packet id, as the client reads them (0x537d90 reads 0x38,
	// 0x4d64d0 case 1 uses them). Fields the client code does not read are filled as the native server
	// fills them (0x9bd980) where it is known.
	struct Accepted {
		uint8_t sync = 0;           // +0x00: the request's sync byte; the reply is taken for the pending request with it (0x4dee10)
		uint32_t abilityId = 0;     // +0x04: looked up without a null check (0x9dac00 -> +0x18); must be a known ability
		uint32_t abilityIndex = 0;  // +0x08: above 0, sets the byte [0x11bec40 + 0x24 + 0x16 + it] (0x4d64d0; what it means is INFERRED, a per-slot use flag)
		ReplyTimes times;           // +0x10 start, +0x18 commit, +0x20 cooldown end (each 64 bits, server ms, converted by 0x9d2a00)
		uint64_t globalCooldownEnd = 0; // +0x28: the global cooldown (+0x240, +0x248 = now < it)
		uint32_t step = keepStep;   // +0x30: not read by the client; the native server puts the step it played there (0x9bd980)
		uint32_t userData = keepStep; // +0x34: the client's next step, -1 keeps it (0x4dee10)
	};
	using ReplyBytes = std::array<uint8_t, 0x38>;
	ReplyBytes EncodeAccepted(const Accepted& reply);

	// Type 4, released: the client ends its current action if the sync byte matches (0x4d64d0 case 4 reads
	// only +0 and +1). The native server sends it when a cast lets go of its player's hero, from
	// nAbility.ReleaseAgent (0xa65360) and at the cast's end (0x9e09d0), 0x38 bytes with +0x10 zero (0x9bdae0).
	ReplyBytes EncodeReleased(uint8_t sync);

	// SetAnimationState's 0x19 bytes after the packet id, as 0x53a1f0 reads them: object, state, start time
	// (64 bits), overlay (1 byte), scale (float, the rate), gate (32 bits, compared with the hero's action
	// sync +0x1c). The client skips one for its own hero when the gate is its current action's sync and the
	// state is the one it predicted (+0x30, not 0).
	using AnimationBytes = std::array<uint8_t, 0x19>;
	AnimationBytes EncodeAnimationState(uint32_t objectId, uint32_t state, uint64_t timestamp, bool overlay, float scale, uint32_t gate);
}

#endif
