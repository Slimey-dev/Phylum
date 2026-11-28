
// Include
#include "heroaction.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// Game
namespace Game::HeroAction {
	namespace {
		template<typename T, size_t N>
		void Put(std::array<uint8_t, N>& bytes, size_t offset, T value) {
			// Little-endian, as the client reads it.
			std::memcpy(bytes.data() + offset, &value, sizeof(T));
		}
	}

	Step ChooseStep(const Sequence& sequence, bool basic, uint32_t userData, uint32_t randomPick) {
		// 0x9de510: no step for an ability that is not basic and not picked at random.
		if (!basic && sequence.selection == Selection::Sequence) {
			return {};
		}

		const uint32_t count = std::max<uint32_t>(sequence.count, 1);
		Step step;
		step.play = userData < count ? userData : 0;
		switch (sequence.selection) {
			case Selection::Sequence:
				step.next = (*step.play + 1) % count;
				break;

			case Selection::Random:
				step.next = randomPick % count;
				break;

			case Selection::Rank:
			default:
				// The counter stays where it was.
				step.next = userData;
				break;
		}
		return step;
	}

	float AttackSpeedFactor(float attackSpeedScale) {
		return std::max(-0.9f, attackSpeedScale) + 1.f;
	}

	float AnimationRate(bool basic, float attackSpeedScale) {
		if (!basic) {
			return 1.f;
		}
		return std::max(0.f, AttackSpeedFactor(attackSpeedScale));
	}

	uint64_t CastMilliseconds(float seconds, bool basic, float attackSpeedScale) {
		if (!(seconds > 0)) {
			return 0;
		}
		const double milliseconds = std::round(static_cast<double>(seconds) * 1000.0);
		if (!basic) {
			return static_cast<uint64_t>(milliseconds);
		}
		return static_cast<uint64_t>(std::round(milliseconds / AttackSpeedFactor(attackSpeedScale)));
	}

	ReplyTimes MakeReplyTimes(uint64_t start, const StepTiming& timing, bool basic, float attackSpeedScale, bool manual, uint32_t cooldownMs) {
		ReplyTimes times;
		times.start = start;
		times.commit = start + CastMilliseconds(timing.release, basic, attackSpeedScale);
		if (cooldownMs == 0) {
			times.cooldownEnd = start;
		} else if (manual) {
			times.cooldownEnd = start + CastMilliseconds(timing.hit, basic, attackSpeedScale) + cooldownMs;
		} else {
			times.cooldownEnd = start + cooldownMs;
		}
		return times;
	}

	uint64_t FreeAt(const ReplyTimes& times, std::optional<uint32_t> minimumChannelMs) {
		if (!minimumChannelMs) {
			return times.commit;
		}
		// 0x4dec20 compares start + the raw +0x158 with the client's now: no attack speed, no channel time.
		return std::min(times.commit, times.start + *minimumChannelMs);
	}

	bool IsBusy(const std::optional<BusyWindow>& window, uint32_t objectId, uint64_t nowMs) {
		return window && window->objectId == objectId && nowMs < window->end;
	}

	bool IsResendOfAccepted(const std::optional<BusyWindow>& window, uint32_t objectId, uint8_t sync, uint64_t nowMs) {
		return IsBusy(window, objectId, nowMs) && window->sync == sync;
	}

	ReplyBytes EncodeAccepted(const Accepted& reply) {
		ReplyBytes bytes {};
		bytes[0x00] = reply.sync;
		bytes[0x01] = 0x01;
		Put(bytes, 0x04, reply.abilityId);
		Put(bytes, 0x08, reply.abilityIndex);
		Put(bytes, 0x10, reply.times.start);
		Put(bytes, 0x18, reply.times.commit);
		Put(bytes, 0x20, reply.times.cooldownEnd);
		Put(bytes, 0x28, reply.globalCooldownEnd);
		Put(bytes, 0x30, reply.step);
		Put(bytes, 0x34, reply.userData);
		return bytes;
	}

	ReplyBytes EncodeReleased(uint8_t sync) {
		ReplyBytes bytes {};
		bytes[0x00] = sync;
		bytes[0x01] = 0x04;
		return bytes;
	}

	AnimationBytes EncodeAnimationState(uint32_t objectId, uint32_t state, uint64_t timestamp, bool overlay, float scale, uint32_t gate) {
		AnimationBytes bytes {};
		Put(bytes, 0x00, objectId);
		Put(bytes, 0x04, state);
		Put(bytes, 0x08, timestamp);
		bytes[0x10] = overlay ? 1 : 0;
		Put(bytes, 0x11, scale);
		Put(bytes, 0x15, gate);
		return bytes;
	}
}
