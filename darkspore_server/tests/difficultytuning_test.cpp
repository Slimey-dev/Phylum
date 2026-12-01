
#include <doctest/doctest.h>

#include "game/difficultytuning.h"

#include <pugixml.hpp>

using namespace Game;

TEST_CASE("rating conversion is read from the game's nested entries") {
	pugi::xml_document document;
	REQUIRE(document.load_string(R"(
		<difficultytuning>
			<HealthPercentIncrease><entry><entry>99.0</entry></entry></HealthPercentIncrease>
			<RatingConversion>
				<entry><entry>10.00000</entry></entry>
				<entry><entry>10.53000</entry></entry>
				<entry><entry>11.11000</entry></entry>
			</RatingConversion>
		</difficultytuning>)"));

	const auto tuning = DifficultyTuning::FromXml(document.child("difficultytuning"));
	CHECK(tuning.GetRatingConversion(1) == doctest::Approx(10.f));
	CHECK(tuning.GetRatingConversion(2) == doctest::Approx(10.53f));
	CHECK(tuning.GetRatingConversion(3) == doctest::Approx(11.11f));
}

TEST_CASE("rating conversion outside the table gives the nearest end") {
	const DifficultyTuning tuning({ 10.f, 20.f, 30.f });
	CHECK(tuning.GetRatingConversion(0) == 10.f);
	CHECK(tuning.GetRatingConversion(99) == 30.f);
}

TEST_CASE("rating conversion with no table is zero") {
	const DifficultyTuning tuning;
	CHECK(tuning.GetRatingConversion(1) == 0.f);
}

TEST_CASE("health and damage rows are read from the nested entries") {
	// The first five rows of the game's file.
	pugi::xml_document document;
	REQUIRE(document.load_string(R"(
		<difficultytuning>
			<HealthPercentIncrease>
				<entry><entry>0.60000</entry></entry>
				<entry><entry>0.72000</entry></entry>
				<entry><entry>0.86000</entry></entry>
				<entry><entry>1.03000</entry></entry>
				<entry><entry>1.28000</entry></entry>
			</HealthPercentIncrease>
			<DamagePercentIncrease>
				<entry><entry>1.00000</entry></entry>
				<entry><entry>1.05000</entry></entry>
				<entry><entry>1.10000</entry></entry>
				<entry><entry>1.16000</entry></entry>
				<entry><entry>1.39000</entry></entry>
			</DamagePercentIncrease>
			<StarModeHealthMult>1.20000</StarModeHealthMult>
			<StarModeDamageMult>1.05000</StarModeDamageMult>
		</difficultytuning>)"));

	const auto tuning = DifficultyTuning::FromXml(document.child("difficultytuning"));
	CHECK(tuning.GetHealthIncrease(1) == doctest::Approx(0.6f));
	CHECK(tuning.GetHealthIncrease(5) == doctest::Approx(1.28f));
	CHECK(tuning.GetHealthIncrease(99) == doctest::Approx(1.28f));
	CHECK(tuning.GetDamageIncrease(1) == doctest::Approx(1.f));
	CHECK(tuning.GetDamageIncrease(5) == doctest::Approx(1.39f));
	CHECK(tuning.GetStarModeHealthMult() == doctest::Approx(1.2f));
	CHECK(tuning.GetStarModeDamageMult() == doctest::Approx(1.05f));
}

TEST_CASE("missing health, damage and star values change nothing") {
	pugi::xml_document document;
	REQUIRE(document.load_string("<difficultytuning><StarModeHealthMult/></difficultytuning>"));

	const auto tuning = DifficultyTuning::FromXml(document.child("difficultytuning"));
	CHECK(tuning.GetHealthIncrease(1) == 1.f);
	CHECK(tuning.GetDamageIncrease(1) == 1.f);
	CHECK(tuning.GetStarModeHealthMult() == 1.f);
	CHECK(tuning.GetStarModeDamageMult() == 1.f);
}

TEST_CASE("item level ranges are read as x and y pairs") {
	pugi::xml_document document;
	REQUIRE(document.load_string(R"(
		<difficultytuning>
			<ItemLevelRange>
				<entry><entry><x>1.00000</x><y>11.00000</y></entry></entry>
				<entry><entry><x>12.00000</x><y>12.00000</y></entry></entry>
			</ItemLevelRange>
		</difficultytuning>)"));
	const auto tuning = DifficultyTuning::FromXml(document.child("difficultytuning"));
	CHECK(tuning.ItemLevelRangeCount() == 2);
	CHECK(tuning.GetItemLevelRange(1).second == 11.f);
	CHECK(tuning.GetItemLevelRange(2).first == 12.f);
	CHECK(tuning.GetItemLevelRange(3).second == 0.f);
	CHECK(tuning.GetItemLevelRange(0).second == 0.f);
}
