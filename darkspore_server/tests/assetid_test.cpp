// Include
#include "utils/functions.h"

#include <doctest/doctest.h>

// The game data writes asset ids in hex. A hero noun read as 0 went out with asset 0 in its
// labsCharacter, and the squad HUD draws no portrait for that.
TEST_CASE("an asset id written in hex is read as hex") {
	// Blitz Alpha (PC_EL_Rogue.Noun), Wraith Alpha (PC_SN_Tank.Noun), Goliath Alpha (PC_TE_Tank2.Noun).
	CHECK(utils::parse_hex_id("0xA93AFF21") == 0xA93AFF21ull);
	CHECK(utils::parse_hex_id("0x034740CA") == 0x34740CAull);
	CHECK(utils::parse_hex_id("0x3A3A3AC") == 0x3A3A3ACull);
	CHECK(utils::parse_hex_id("0x10D131EC") == 0x10D131ECull);
	CHECK(utils::parse_hex_id("0x0") == 0);
	CHECK(utils::parse_hex_id("") == 0);
	// What the decimal read gave for every noun.
	CHECK(utils::to_number<uint64_t>(std::string("0xA93AFF21")) == 0);
}
