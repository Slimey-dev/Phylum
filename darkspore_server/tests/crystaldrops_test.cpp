
// Include
#include "game/crystaldrops.h"

#include <doctest/doctest.h>
#include <pugixml.hpp>

#include <deque>
#include <string>

using namespace Game;

namespace {
	class Draws : public LootRandom {
		public:
			Draws(std::deque<float> units, uint32_t below) : mUnits(std::move(units)), mBelow(below) {}
			float Unit() override {
				if (mUnits.empty()) return 0.5f;
				const float u = mUnits.front();
				mUnits.pop_front();
				return u;
			}
			uint32_t Below(uint32_t n) override { return mBelow % n; }
		private:
			std::deque<float> mUnits;
			uint32_t mBelow;
	};

	CrystalTuning Tuning() {
		pugi::xml_document document;
		REQUIRE(document.load_string(R"(<crystaltuning>
			<CrystalLevel>
				<entry><offset>0</offset><probability>0.75</probability></entry>
				<entry><offset>2</offset><probability>0.25</probability></entry>
			</CrystalLevel>
			<crystal>
				<entry><minLevel>11</minLevel><maxLevel>1000</maxLevel><weight>100</weight><mpNoun>crystal_attackspeed.Noun</mpNoun></entry>
				<entry><minLevel>11</minLevel><maxLevel>1000</maxLevel><weight>20</weight><mpNoun>crystal_attackspeed_rare.Noun</mpNoun></entry>
				<entry><minLevel>11</minLevel><maxLevel>1000</maxLevel><weight>0</weight><mpNoun>crystal_knockback.Noun</mpNoun></entry>
				<entry><minLevel>30</minLevel><maxLevel>1000</maxLevel><weight>100</weight><mpNoun>crystal_late.Noun</mpNoun></entry>
			</crystal>
		</crystaltuning>)"));
		return CrystalTuning::FromXml(document.child("crystaltuning"));
	}
}

TEST_CASE("no crystal drops below difficulty 4") {
	Draws random({}, 0);
	CHECK_FALSE(CrystalDropRule::Passes(3, 1000, 0.f, random));
	CHECK(CrystalDropRule::Passes(4, 1000, 0.f, random));
}

TEST_CASE("the crystal chance is value * 0.15 percent, times 1 + CrystalFind") {
	// value 100: 15 %; Below(100) 14 passes, 15 does not.
	Draws low({}, 14);
	CHECK(CrystalDropRule::Passes(4, 100, 0.f, low));
	Draws high({}, 15);
	CHECK_FALSE(CrystalDropRule::Passes(4, 100, 0.f, high));
	Draws found({}, 15);
	CHECK(CrystalDropRule::Passes(4, 100, 0.5f, found)); // 22.5 %
}

TEST_CASE("crystal rounds: one per player, a boss one or two") {
	Draws random({ 0.6f, 0.4f }, 0);
	CHECK(CrystalDropRule::Rounds(0, 1, random) == 1);
	CHECK(CrystalDropRule::Rounds(7, 2, random) == 2);
	CHECK(CrystalDropRule::Rounds(2, 1, random) == 2);
	CHECK(CrystalDropRule::Rounds(2, 1, random) == 1);
}

TEST_CASE("the crystal level is sub + 10 tier plus a drawn offset") {
	const auto tuning = Tuning();
	Draws first({ 0.5f }, 0);
	CHECK(tuning.RollLevel(4, first) == 14);
	Draws second({ 0.9f }, 0);
	CHECK(tuning.RollLevel(5, second) == 21 + 2);
}

TEST_CASE("the crystal noun is drawn by weight among those whose range holds the level") {
	const auto tuning = Tuning();
	Draws common({ 0.5f }, 0);
	CHECK(tuning.RollCrystal(14, common)->noun == "crystal_attackspeed.Noun");
	Draws rare({ 0.9f }, 0);
	CHECK(tuning.RollCrystal(14, rare)->noun == "crystal_attackspeed_rare.Noun");
	Draws low({ 0.5f }, 0);
	CHECK(tuning.RollCrystal(5, low) == nullptr);
	// At 30 the late one joins: 100 / 220 each for it and the common one.
	Draws late({ 0.99f }, 0);
	CHECK(tuning.RollCrystal(30, late)->noun == "crystal_late.Noun");
}
