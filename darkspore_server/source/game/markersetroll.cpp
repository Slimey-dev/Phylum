
// Include
#include "markersetroll.h"

#include "utils/functions.h"

#include <algorithm>
#include <format>
#include <map>
#include <numeric>

// Game
namespace Game {
	namespace {
		// The group the client loads whole (lowercase FNV-1 of "none").
		constexpr uint32_t noneGroupHash = utils::hash_id("none");
		static_assert(noneGroupHash == 0x2ca33bdb);

		constexpr uint32_t multiplier = 0x278dde6d;
		constexpr double twoToMinus32 = 1.0 / 4294967296.0;

		// Whether the mask has the bit of each of the markerset's conditions.
		bool ConditionsAllowed(const VariantEntry& entry, uint32_t mask) {
			return std::all_of(entry.conditions.begin(), entry.conditions.end(), [mask](uint32_t condition) {
				return (mask & (1u << (condition & 31))) != 0;
			});
		}
	}

	// ClientVariantRandom
	ClientVariantRandom::ClientVariantRandom(uint32_t seed) : mState(seed != 0 ? seed : 0xaaaaaaaa) {}

	double ClientVariantRandom::Next() {
		mState *= multiplier;
		// Exact in a double: a 32-bit integer times a power of two, plus a half.
		const double draw = static_cast<double>(static_cast<int32_t>(mState)) * twoToMinus32 + 0.5;
		return draw >= 1.0 ? 0.0 : draw;
	}

	bool IsUnrolledVariantGroup(const std::string& group) {
		return group.empty() || utils::hash_id(group) == noneGroupHash;
	}

	std::optional<size_t> PickVariant(const std::vector<float>& weights, double draw) {
		if (weights.empty()) {
			return std::nullopt;
		}

		// The sum in the Level's order, single precision, as the client adds them.
		float total = 0.f;
		for (const float weight : weights) {
			total += weight;
		}
		if (total == 0.f) {
			// 1 / 0 makes every normalised weight not a number, so no compare holds.
			return std::nullopt;
		}
		const float inverse = 1.f / total;

		std::vector<std::pair<float, size_t>> order;
		order.reserve(weights.size());
		for (size_t i = 0; i < weights.size(); ++i) {
			order.emplace_back(weights[i] * inverse, i);
		}
		// Ties keep their order, as the client's insertion sort does for groups of up to 28 (larger ones go
		// through its quick sort first, which no shipped group needs: the largest has 4).
		std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

		float running = 0.f;
		for (const auto& [normalised, index] : order) {
			// Added in the FPU and compared before the store rounds it back to a float. Two floats add up
			// exactly in a double, so this is the client's compare whether its FPU runs at double or
			// extended precision (at single precision only a draw within ~1e-7 of a boundary could differ;
			// the shipped seeds' nearest is 4e-4 away, notes5/machines/roll_all.txt).
			const double sum = static_cast<double>(running) + static_cast<double>(normalised);
			running = static_cast<float>(sum);
			if (sum >= draw) {
				return index;
			}
		}
		return std::nullopt;
	}

	VariantRoll RollClientVariants(const std::vector<VariantEntry>& entries, uint32_t seed, uint32_t mask) {
		VariantRoll roll;

		// The groups, keyed by their unsigned hash: the client's map rolls them in this order.
		std::map<uint32_t, std::vector<const VariantEntry*>> groups;
		for (const auto& entry : entries) {
			if (!ConditionsAllowed(entry, mask)) {
				continue;
			}
			if (IsUnrolledVariantGroup(entry.group)) {
				roll.markersets.push_back(entry.name);
			} else {
				groups[utils::hash_id(entry.group)].push_back(&entry);
			}
		}

		ClientVariantRandom random(seed);
		for (const auto& [hash, members] : groups) {
			std::vector<float> weights;
			weights.reserve(members.size());
			for (const auto* member : members) {
				weights.push_back(member->weight);
			}

			// One draw per group, whether or not it picks anything.
			VariantGroupRoll group;
			group.group = members.front()->group;
			group.groupHash = hash;
			group.draw = random.Next();
			if (const auto index = PickVariant(weights, group.draw)) {
				group.chosen = members[*index]->name;
				roll.markersets.push_back(group.chosen);
			}
			roll.groups.push_back(std::move(group));
		}
		return roll;
	}

	std::vector<std::string> ClientDrawnMarkersets(const std::vector<VariantEntry>& entries, uint32_t seed, uint32_t mask, bool clientRoll) {
		if (clientRoll) {
			return RollClientVariants(entries, seed, mask).markersets;
		}

		std::vector<std::string> names;
		for (const auto& entry : entries) {
			if (ConditionsAllowed(entry, mask) && IsUnrolledVariantGroup(entry.group)) {
				names.push_back(entry.name);
			}
		}
		return names;
	}

	uint32_t LevelVariantSeed(const std::string& level, uint32_t attempt) {
		return utils::hash_id(std::format("{}_ai_{}.Markerset", level, attempt));
	}

	std::optional<HordeSeed> PickHordeSeed(const std::vector<VariantEntry>& entries, const std::string& level,
		const std::function<bool(const std::string&)>& hasHorde, uint32_t maxAttempts, uint32_t mask) {
		for (uint32_t attempt = 1; attempt <= maxAttempts; ++attempt) {
			const uint32_t seed = LevelVariantSeed(level, attempt);
			for (const auto& name : RollClientVariants(entries, seed, mask).markersets) {
				if (hasHorde(name)) {
					return HordeSeed { seed, attempt, name };
				}
			}
		}
		return std::nullopt;
	}
}
