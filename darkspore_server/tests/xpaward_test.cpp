
// Include
#include "game/difficultytuning.h"
#include "game/xpaward.h"
#include "game/xptable.h"

#include <doctest/doctest.h>
#include <pugixml.hpp>

using namespace Game;

namespace {
	DifficultyTuning Tuning() {
		pugi::xml_document document;
		REQUIRE(document.load_string(R"(
			<difficultytuning>
				<ExpectedAvatarLevel>
					<entry><entry>4</entry></entry>
					<entry><entry>5</entry></entry>
					<entry><entry>5</entry></entry>
				</ExpectedAvatarLevel>
			</difficultytuning>)"));
		return DifficultyTuning::FromXml(document.child("difficultytuning"));
	}
}

TEST_CASE("1-1 earns one level's span at the expected level 4") {
	const auto tuning = Tuning();
	CHECK(tuning.GetExpectedAvatarLevel(1) == 4);
	CHECK(XpAward::ForLevel(1, tuning) == 3000);
	CHECK(XpAward::ForLevel(2, tuning) == 3000); // level 5: 9000 - 6000
	CHECK(XpAward::ForLevel(99, tuning) == 0);
	CHECK(XpAward::SpanOfLevel(1) == 100);
	CHECK(XpAward::SpanOfLevel(0) == 100);
}

TEST_CASE("a fresh account goes from level 1 to 3 with 1-1's award") {
	const auto result = XpAward::Apply(1, 0, 3000);
	CHECK(result.xp == 3000);
	CHECK(result.level == 3);
	CHECK(result.level == XpTable::LevelForXp(result.xp));
}

TEST_CASE("an account at the cap gains nothing and keeps its level") {
	const auto capped = XpAward::Apply(100, XpTable::maxClientXp, 3000);
	CHECK(capped.xp == XpTable::maxClientXp);
	CHECK(capped.level == 100);
	const auto nearly = XpAward::Apply(99, 2410000, 3000);
	CHECK(nearly.xp == 2410500);
	CHECK(nearly.level == 99);
	// The level is never lowered, even when the XP says less.
	const auto high = XpAward::Apply(50, 0, 100);
	CHECK(high.level == 50);
	CHECK(XpAward::Apply(1, 0, 0).level == 1);
}
