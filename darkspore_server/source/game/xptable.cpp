
// Include
#include "xptable.h"

#include <algorithm>

// Game
namespace Game::XpTable {
	const std::array<uint32_t, levels> table {
		100, 200, 3000, 6000, 9000,
		12000, 15000, 18000, 21000, 24500,
		28500, 33000, 38000, 43000, 48000,
		53000, 58000, 63000, 68000, 73000,
		78000, 83000, 88000, 93500, 99500,
		106000, 113000, 120500, 128500, 137000,
		146000, 155500, 165500, 176000, 187000,
		198500, 210500, 223000, 236000, 249500,
		263500, 278000, 293000, 308500, 324500,
		341000, 358000, 375500, 393500, 412000,
		431000, 451000, 471500, 492500, 514000,
		536000, 558500, 581500, 605000, 629000,
		653500, 678500, 704500, 731500, 759500,
		788500, 818500, 849500, 881500, 914500,
		948500, 983500, 1019500, 1056500, 1094500,
		1133500, 1173500, 1214500, 1256500, 1299500,
		1343500, 1388500, 1434500, 1481500, 1529500,
		1578500, 1628500, 1679500, 1731500, 1784500,
		1839500, 1896500, 1955500, 2016500, 2080500,
		2149500, 2225500, 2310500, 2410500
	};

	uint32_t LevelForXp(uint32_t xp) {
		for (size_t i = 0; i < table.size(); ++i) {
			if (table[i] >= xp) {
				return static_cast<uint32_t>(i + 1);
			}
		}
		return 1;
	}

	uint32_t MinXpForLevel(uint32_t level) {
		if (level < 2) {
			return 0;
		}
		return table[std::min<size_t>(level - 2, table.size() - 1)] + 1;
	}

	double PercentForXp(uint32_t xp) {
		const auto level = LevelForXp(xp);
		const auto low = static_cast<double>(MinXpForLevel(level));
		const auto high = static_cast<double>(table[level - 1]);
		return (static_cast<double>(xp) - low) / (high - low) * 100.0;
	}

	uint32_t ClientXp(uint32_t xp) {
		return std::min(xp, maxClientXp);
	}

	uint32_t NormaliseLevel(uint32_t level) {
		return std::clamp<uint32_t>(level, 1, maxAccountLevel);
	}

	uint32_t NormaliseXp(uint32_t level, uint32_t xp) {
		level = NormaliseLevel(level);
		if (level > levels) {
			return maxClientXp;
		}
		return std::clamp(xp, MinXpForLevel(level), table[level - 1]);
	}

	float AvatarXpField(uint32_t level, uint32_t xp) {
		return static_cast<float>(ClientXp(NormaliseXp(level, xp)));
	}
}
