// Include
#include "accountid.h"

#include <cstdlib>
#include <random>

// SporeNet
namespace SporeNet {
	int64_t NewAccountId() {
		std::random_device device;
		std::uniform_int_distribution<int64_t> distribution(0, RAND_MAX);
		return distribution(device);
	}
}
