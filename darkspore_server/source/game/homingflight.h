
#ifndef _GAME_HOMINGFLIGHT_HEADER
#define _GAME_HOMINGFLIGHT_HEADER

// Include
#include <glm/glm.hpp>

// Game
namespace Game {
	// A homing shot's steering, as the client's mover (0xa30450) does it each tick.
	//
	// Without a homing delay the shot turns towards its target at its turn rate. With one
	// (ZelemBasicRangedHoming: 1 s) the delay is a period, not a wait before homing starts: the shot
	// flies along a kept direction for one period, hangs in the air for the next (its speed is 1e-4),
	// then aims at where its target is now and flies again. The client flies its own copy this way, so
	// a server shot that flew straight on landed its hit while the client's still hung in the air (play
	// test 2026-11-30: "they go slow and then stop and I don't see when they hit me").
	struct HomingState {
		// Time into the current period (locomotion +0xb4).
		float timer = 0;
		// The shot hangs in the air this period (+0xc4).
		bool paused = false;
		// The direction kept for a flying period (+0xb8), the launch direction at first.
		glm::vec3 direction {};
	};

	// Radians per second for a shot whose own turn rate is 0 or less (the client's default, pi).
	constexpr float kHomingDefaultTurnRate = 3.14159274f;
	// A hanging shot's speed.
	constexpr float kHomingPausedSpeed = 1e-4f;

	// The shot's velocity after one tick. `toTarget` is the unit direction from the shot to its target.
	glm::vec3 SteerHoming(HomingState& state, const glm::vec3& velocity, const glm::vec3& toTarget, float speed, float delay,
		float turnRate, float deltaTime);
}

#endif
