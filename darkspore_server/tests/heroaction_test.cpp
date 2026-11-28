#include <doctest/doctest.h>

#include "game/heroaction.h"

#include <cstring>

using namespace Game::HeroAction;

namespace {
	template<typename T, size_t N>
	T Get(const std::array<uint8_t, N>& bytes, size_t offset) {
		T value {};
		std::memcpy(&value, bytes.data() + offset, sizeof(T));
		return value;
	}

	// The Sentinel's basic (ability_energysentinel_basic.lua): three swings in sequence.
	constexpr Sequence sentinel { Selection::Sequence, 3 };
	constexpr StepTiming sentinelSteps[] = { { 0.2f, 0.5f }, { 0.2f, 0.5f }, { 0.3f, 0.9f } };
}

TEST_CASE("a basic plays the step the client predicted and replies the one after it") {
	// The client predicts with the userData of the last reply (0x4d5a90), so the server plays that one.
	auto step = ChooseStep(sentinel, true, 0, 0);
	REQUIRE(step.play.has_value());
	CHECK(*step.play == 0);
	CHECK(step.next == 1);

	step = ChooseStep(sentinel, true, 1, 0);
	CHECK(*step.play == 1);
	CHECK(step.next == 2);

	// The last swing wraps to the first (0x9de510).
	step = ChooseStep(sentinel, true, 2, 0);
	CHECK(*step.play == 2);
	CHECK(step.next == 0);
}

TEST_CASE("a step past the sequence plays the first swing") {
	// After a swap from a hero with more swings the client's step can be past this one's.
	const auto step = ChooseStep({ Selection::Sequence, 2 }, true, 4, 0);
	CHECK(*step.play == 0);
	CHECK(step.next == 1);
}

TEST_CASE("a basic without a sequence plays its one animation and replies step 0") {
	const auto step = ChooseStep({}, true, 3, 0);
	CHECK(*step.play == 0);
	CHECK(step.next == 0);
}

TEST_CASE("an ability that is not basic and not random has no step and keeps the client's") {
	const auto step = ChooseStep({ Selection::Sequence, 3 }, false, 2, 0);
	CHECK_FALSE(step.play.has_value());
	CHECK(step.next == keepStep);

	const auto plain = ChooseStep({}, false, 1, 0);
	CHECK_FALSE(plain.play.has_value());
	CHECK(plain.next == keepStep);
}

TEST_CASE("random selection replies a random step, rank leaves it") {
	const auto random = ChooseStep({ Selection::Random, 4 }, false, 1, 10);
	CHECK(*random.play == 1);
	CHECK(random.next == 2);

	const auto rank = ChooseStep({ Selection::Rank, 3 }, true, 2, 7);
	CHECK(*rank.play == 2);
	CHECK(rank.next == 2);
}

TEST_CASE("attack speed shortens a basic's times and speeds its animation up") {
	CHECK(AttackSpeedFactor(0.f) == doctest::Approx(1.f));
	CHECK(AttackSpeedFactor(0.5f) == doctest::Approx(1.5f));
	// Never slower than a tenth (0x4d5a90, 0x9e0ae0).
	CHECK(AttackSpeedFactor(-2.f) == doctest::Approx(0.1f));

	// The rate SetAnimationState carries (0xa66a50): faster, not the client's own time scale 1 / factor.
	CHECK(AnimationRate(true, 0.5f) == doctest::Approx(1.5f));
	CHECK(AnimationRate(true, -0.5f) == doctest::Approx(0.5f));
	CHECK(AnimationRate(false, 0.5f) == doctest::Approx(1.f));

	CHECK(CastMilliseconds(0.9f, true, 0.5f) == 600);
	CHECK(CastMilliseconds(0.9f, false, 0.5f) == 900);
	CHECK(CastMilliseconds(0.f, true, 0.f) == 0);
}

TEST_CASE("the reply commits at the step's release, not at its start") {
	// Native 0x9e0ae0: commit = start + GetTimeToRelease, the busy window the client defers moves in.
	const uint64_t start = 1'000'000;
	const auto times = MakeReplyTimes(start, sentinelSteps[2], true, 0.f, false, 500);
	CHECK(times.start == start);
	CHECK(times.commit == start + 900);
	CHECK(times.commit != times.start);
	// Paid at the start: the cooldown runs from there.
	CHECK(times.cooldownEnd == start + 500);

	// Faster attacks let go sooner.
	const auto fast = MakeReplyTimes(start, sentinelSteps[2], true, 0.5f, false, 500);
	CHECK(fast.commit == start + 600);
}

TEST_CASE("a manual cooldown ends a cooldown after the hit") {
	// template_ability_melee pays at the hit (PayCooldownAndMana after WaitUntilTime(hit)), so the server
	// takes the next swing only at start + hit + cooldown. Told start + cooldown, the client asked early.
	const uint64_t start = 5000;
	const auto times = MakeReplyTimes(start, sentinelSteps[0], true, 0.f, true, 500);
	CHECK(times.commit == start + 500);
	CHECK(times.cooldownEnd == start + 200 + 500);

	const auto fast = MakeReplyTimes(start, sentinelSteps[2], true, 0.5f, true, 333);
	CHECK(fast.cooldownEnd == start + 200 + 333);
}

TEST_CASE("no release time and no cooldown leave the window at the start") {
	const auto times = MakeReplyTimes(42, {}, false, 0.f, false, 0);
	CHECK(times.commit == 42);
	CHECK(times.cooldownEnd == 42);
}

TEST_CASE("a hero is busy until the end of its last request's window") {
	std::optional<BusyWindow> window = BusyWindow { 7, 12, 1500 };
	CHECK(IsBusy(window, 7, 1499));
	CHECK_FALSE(IsBusy(window, 7, 1500));
	CHECK_FALSE(IsBusy(window, 8, 1000));
	CHECK_FALSE(IsBusy(std::nullopt, 7, 0));
}

TEST_CASE("a request sent again with the accepted request's sync is that request, while the window lasts") {
	// Play test 2026-11-28: EnergySentinelActive (sync 211) accepted, then the client's pursuit sent sync 211
	// again with index 4 in the same ms, refused "no ability".
	std::optional<BusyWindow> window = BusyWindow { 2, 211, 1500 };
	CHECK(IsResendOfAccepted(window, 2, 211, 1000));
	// A new request has a new sync byte; another hero, or after the window, is not that request.
	CHECK_FALSE(IsResendOfAccepted(window, 2, 212, 1000));
	CHECK_FALSE(IsResendOfAccepted(window, 3, 211, 1000));
	CHECK_FALSE(IsResendOfAccepted(window, 2, 211, 1500));
	CHECK_FALSE(IsResendOfAccepted(std::nullopt, 2, 211, 0));
}

TEST_CASE("a channel frees the client after its minimum channel time, not at its commit") {
	// Missile Tempest's channel (ability_missiletempestactive.lua): released at 4.5 s, channelled, no
	// minimumChannelTimeMs, so the field table's 1500 (0xf895d0). 0x4dec20 frees the hero from then on.
	const uint64_t start = 10000;
	const auto channel = MakeReplyTimes(start, { 0.f, 4.5f }, false, 0.f, false, 0);
	CHECK(channel.commit == start + 4500);
	CHECK(FreeAt(channel, 1500u) == start + 1500);

	// Not channelled: the commit.
	CHECK(FreeAt(channel, std::nullopt) == start + 4500);

	// A channel shorter than its minimum ends at its commit (0x4d52c0 drops the action then).
	const auto shortChannel = MakeReplyTimes(start, { 0.f, 0.8f }, false, 0.f, false, 0);
	CHECK(FreeAt(shortChannel, 1500u) == start + 800);

	// The minimum is the definition's raw milliseconds: attack speed does not shorten it.
	const auto fastChannel = MakeReplyTimes(start, { 0.f, 4.5f }, true, 1.f, false, 0);
	CHECK(fastChannel.commit == start + 2250);
	CHECK(FreeAt(fastChannel, 1500u) == start + 1500);
	CHECK(FreeAt(fastChannel, 0u) == start);
}

TEST_CASE("the accepted reply puts every field where 0x4d64d0 reads it") {
	Accepted reply;
	reply.sync = 0x2a;
	reply.abilityId = 0x38772a6d;
	reply.abilityIndex = 2;
	reply.times = { 1000, 1500, 1700 };
	reply.globalCooldownEnd = 1000;
	reply.step = 1;
	reply.userData = 2;

	const auto bytes = EncodeAccepted(reply);
	CHECK(bytes.size() == 0x38);
	CHECK(bytes[0x00] == 0x2a);
	CHECK(bytes[0x01] == 0x01);
	CHECK(Get<uint32_t>(bytes, 0x04) == 0x38772a6d);
	CHECK(Get<uint32_t>(bytes, 0x08) == 2);
	CHECK(Get<uint32_t>(bytes, 0x0c) == 0);
	CHECK(Get<uint64_t>(bytes, 0x10) == 1000);
	CHECK(Get<uint64_t>(bytes, 0x18) == 1500);
	CHECK(Get<uint64_t>(bytes, 0x20) == 1700);
	CHECK(Get<uint64_t>(bytes, 0x28) == 1000);
	CHECK(Get<uint32_t>(bytes, 0x30) == 1);
	CHECK(Get<uint32_t>(bytes, 0x34) == 2);
}

TEST_CASE("a release is type 4 with the request's sync, the rest zero") {
	const auto bytes = EncodeReleased(0x11);
	CHECK(bytes[0] == 0x11);
	CHECK(bytes[1] == 0x04);
	for (size_t i = 2; i < bytes.size(); ++i) {
		CHECK(bytes[i] == 0);
	}
}

TEST_CASE("SetAnimationState carries the gate after the rate") {
	const auto bytes = EncodeAnimationState(5, 2442508168u, 123456789ull, false, 1.5f, 0x2a);
	CHECK(bytes.size() == 0x19);
	CHECK(Get<uint32_t>(bytes, 0x00) == 5);
	CHECK(Get<uint32_t>(bytes, 0x04) == 2442508168u);
	CHECK(Get<uint64_t>(bytes, 0x08) == 123456789ull);
	CHECK(bytes[0x10] == 0);
	CHECK(Get<float>(bytes, 0x11) == doctest::Approx(1.5f));
	// Compared whole with the zero-extended sync byte (0x53a1f0).
	CHECK(Get<uint32_t>(bytes, 0x15) == 0x2a);
}
