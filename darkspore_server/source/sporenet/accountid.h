#ifndef _SPORENET_ACCOUNTID_HEADER
#define _SPORENET_ACCOUNTID_HEADER

// Include
#include <cstdint>

// SporeNet
namespace SporeNet {
	// A new account's id, in rand()'s range as before. It does not come from rand(): that is the game
	// scripts' math.random, and a sign-up in the middle of a session must not reseed or move it.
	int64_t NewAccountId();
}

#endif
