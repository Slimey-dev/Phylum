#ifndef _GAME_SQUADSTATE_HEADER
#define _GAME_SQUADSTATE_HEADER

// Include
#include <array>
#include <cstddef>
#include <cstdint>

// Game
namespace Game {
	// SwapAnswer
	// What the client's swap check (LabsPlayer 0x9c2b30) gives for a hero slot, with the message it
	// shows. Only Allowed lets the client ask for the swap (0x4df380, 0x4203f0).
	enum class SwapAnswer : uint8_t {
		Allowed = 0,
		// The slot's deploy deadline is still ahead: "Hero switching is on cooldown" (0xa2bc2e34).
		Cooldown = 1,
		// The deployed hero has SwapDisabled (attribute 58): "Switching is unavailable" (0x46c0bc39).
		SwapDisabled = 2,
		// Slot 3 or more, or that hero is dead: "Cannot switch to a hero that has perished" (0x38571612).
		Perished = 3,
		// Past the squad's size (player+0x1378).
		NotInSquad = 4,
		// The deployed hero is silenced (attribute 14); refused without a word.
		Silenced = 5,
		// The slot is the deployed one, or has no hero (+0xcc of the slot is 0).
		Unavailable = 6
	};

	// SquadState
	// One player's squad as the client judges it from the LabsPlayer data: which heroes are alive and
	// whether a swap may go ahead. The deployed hero counts with its live health, the others with the
	// health their character record holds (player+0x3d8+0x5e8 per slot).
	struct SquadState {
		static constexpr size_t slots = 3;

		struct Hero {
			// Whether the slot holds a hero at all (+0xcc of the slot record; INFERRED its meaning).
			bool present = false;
			float health = 0.f;
			// When the hero may next be deployed (player+0x3a8+0x5e8 per slot), on the game clock.
			uint64_t deployDeadlineMs = 0;
		};

		std::array<Hero, slots> heroes {};
		uint32_t squadSize = 0;
		uint32_t deployedSlot = 0;
		// The deployed hero's live object, which is what the client reads for its slot.
		bool deployedExists = false;
		float deployedHealth = 0.f;
		bool deployedSwapDisabled = false;
		bool deployedSilenced = false;

		// How many heroes are alive (0x9c23f0): above 0 health, the deployed one by its object.
		uint32_t LivingHeroes() const;

		// Whether the deployed hero is down (0 health or no object).
		bool DeployedIsDead() const;

		// The client's answer for swapping to this slot at nowMs (0x9c2b30), checked in its order.
		// A swap does not need the deployed hero alive.
		SwapAnswer Admit(uint32_t slot, uint64_t nowMs) const;

		// The first living hero other than the deployed one, or slots when there is none.
		uint32_t FirstLivingReserve() const;

		// The first dead hero, in slot order, or slots when every hero lives (0x9c3270 stops at it).
		uint32_t FirstDeadHero() const;

		private:
			float HealthOf(uint32_t slot) const;
	};
}

#endif
