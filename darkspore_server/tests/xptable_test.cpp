// Include
#include "game/xptable.h"

#include <doctest/doctest.h>

using namespace Game;

TEST_CASE("the client's XP table gives levels as 0x9cea00 and 0x9cea40 do") {
	CHECK(XpTable::table.size() == 99);
	CHECK(XpTable::table.back() == XpTable::maxClientXp);
	CHECK(XpTable::LevelForXp(0) == 1);
	CHECK(XpTable::LevelForXp(100) == 1);
	CHECK(XpTable::LevelForXp(101) == 2);
	CHECK(XpTable::LevelForXp(10000) == 6);
	CHECK(XpTable::LevelForXp(2410500) == 99);
	// Above the table the client falls back to level 1: why no XP sent may pass 2,410,500.
	CHECK(XpTable::LevelForXp(2410501) == 1);
	CHECK(XpTable::MinXpForLevel(1) == 0);
	CHECK(XpTable::MinXpForLevel(6) == 9001);
	CHECK(XpTable::PercentForXp(2410500) == doctest::Approx(100.0));
	CHECK(XpTable::PercentForXp(9001) == doctest::Approx(0.0));
}

TEST_CASE("account XP is kept inside its level's range of the client table") {
	CHECK(XpTable::NormaliseLevel(0) == 1);
	CHECK(XpTable::NormaliseLevel(150) == 100);
	CHECK(XpTable::NormaliseXp(100, 10000) == 2410500);
	CHECK(XpTable::NormaliseXp(100, 99999999) == 2410500);
	CHECK(XpTable::NormaliseXp(99, 10000) == 2310501);
	CHECK(XpTable::NormaliseXp(6, 10000) == 10000);
	CHECK(XpTable::NormaliseXp(5, 50000) == 9000);
	CHECK(XpTable::NormaliseXp(0, 0) == 0);
}

TEST_CASE("the player's Experience field is total XP, not a wrapped fraction") {
	// The old formula gave (10000 - 2510500) / (0 - 2510500) in uint32: 1.0000023.
	CHECK(XpTable::AvatarXpField(100, 10000) == 2410500.f);
	CHECK(XpTable::AvatarXpField(6, 10000) == 10000.f);
	CHECK(XpTable::AvatarXpField(1, 0) == 0.f);
}
