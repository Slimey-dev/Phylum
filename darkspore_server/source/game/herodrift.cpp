// Include
#include "herodrift.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

// Game
namespace Game {
	namespace {
		float Across(const glm::vec3& a, const glm::vec3& b) {
			return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
		}

		// The value at a share of the sorted list (nearest rank).
		float At(const std::vector<float>& sorted, float share) {
			if (sorted.empty()) {
				return 0;
			}
			const auto rank = static_cast<size_t>(std::ceil(share * static_cast<float>(sorted.size())));
			return sorted[std::clamp<size_t>(rank, 1, sorted.size()) - 1];
		}
	}

	const char* DriftFlagName(DriftFlag flag) {
		switch (flag) {
			case DriftFlag::Ok: return "ok";
			case DriftFlag::TooFast: return "fast";
			case DriftFlag::OffMesh: return "offmesh";
			case DriftFlag::Excused: return "excused";
		}
		return "?";
	}

	DriftResult JudgeStamp(const DriftInput& input) {
		DriftResult result;
		result.drift = Across(input.tracked, input.stamp);
		result.dz = input.stamp.z - input.tracked.z;
		if (input.excused) {
			result.flag = DriftFlag::Excused;
			return result;
		}
		if (input.offMesh > driftOffMeshLimit) {
			result.flag = DriftFlag::OffMesh;
			return result;
		}
		if (input.hasAnchor) {
			const float reach = driftSpeedSlack * input.maxSpeed * static_cast<float>(input.dtMs) / 1000.f + driftDistanceSlack;
			if (Across(input.stamp, input.previousAnchor) > reach) {
				result.flag = DriftFlag::TooFast;
			}
		}
		return result;
	}

	bool ShouldRefuse(DriftFlag flag, bool enforce) {
		return enforce && (flag == DriftFlag::TooFast || flag == DriftFlag::OffMesh);
	}

	void DriftSummary::Add(uint32_t objectId, const DriftResult& result) {
		auto& hero = mHeroes[objectId];
		switch (result.flag) {
			case DriftFlag::Excused:
				++hero.excused;
				// A server move: its drift says nothing of the walk.
				return;
			case DriftFlag::TooFast:
				++hero.fast;
				break;
			case DriftFlag::OffMesh:
				++hero.offMesh;
				break;
			case DriftFlag::Ok:
				break;
		}
		hero.drifts.push_back(result.drift);
	}

	bool DriftSummary::Due(uint64_t nowMs) {
		if (mStartMs == 0) {
			mStartMs = nowMs;
			return false;
		}
		if (nowMs < mStartMs + periodMs) {
			return false;
		}
		mStartMs = nowMs;
		return true;
	}

	std::vector<std::string> DriftSummary::TakeLines() {
		std::vector<std::string> lines;
		// In id order, so a play test's lines read the same way each minute.
		std::map<uint32_t, Hero> ordered(mHeroes.begin(), mHeroes.end());
		for (auto& [id, hero] : ordered) {
			auto drifts = hero.drifts;
			std::sort(drifts.begin(), drifts.end());
			const auto over3 = std::count_if(drifts.begin(), drifts.end(), [](float drift) { return drift > 3.f; });
			lines.push_back(std::format("object={} n={} median={:.2f} p90={:.2f} max={:.2f} over3={} fast={} offmesh={} excused={}", id, drifts.size(),
				At(drifts, 0.5f), At(drifts, 0.9f), drifts.empty() ? 0.f : drifts.back(), over3, hero.fast, hero.offMesh, hero.excused));
		}
		mHeroes.clear();
		return lines;
	}
}
