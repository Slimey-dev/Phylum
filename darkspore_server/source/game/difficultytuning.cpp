
// Include
#include "difficultytuning.h"

#include <pugixml.hpp>

#include <algorithm>
#include <iostream>

// Game
namespace Game {
	namespace {
		// Each value sits one level deeper: <entry><entry>10.0</entry></entry>
		std::vector<float> ReadTable(const pugi::xml_node& root, const char* name) {
			std::vector<float> values;
			for (const auto& entry : root.child(name).children("entry")) {
				values.push_back(entry.child("entry").text().as_float());
			}
			return values;
		}

		float Row(const std::vector<float>& table, uint32_t difficulty, float empty) {
			if (table.empty()) {
				return empty;
			}

			const size_t last = table.size() - 1;
			const size_t index = std::min<size_t>(difficulty > 0 ? difficulty - 1 : 0, last);
			return table[index];
		}
	}

	DifficultyTuning::DifficultyTuning(std::vector<float> ratingConversions) {
		mTables.ratingConversions = std::move(ratingConversions);
	}

	DifficultyTuning::DifficultyTuning(Tables tables) : mTables(std::move(tables)) {}

	DifficultyTuning DifficultyTuning::FromXml(const pugi::xml_node& root) {
		Tables tables;
		tables.ratingConversions = ReadTable(root, "RatingConversion");
		tables.healthIncreases = ReadTable(root, "HealthPercentIncrease");
		tables.damageIncreases = ReadTable(root, "DamagePercentIncrease");
		for (const auto& entry : root.child("ItemLevelRange").children("entry")) {
			const auto pair = entry.child("entry");
			tables.itemLevelRanges.emplace_back(pair.child("x").text().as_float(), pair.child("y").text().as_float());
		}
		tables.expectedAvatarLevels = ReadTable(root, "ExpectedAvatarLevel");
		tables.starModeHealthMult = root.child("StarModeHealthMult").text().as_float(1.f);
		tables.starModeDamageMult = root.child("StarModeDamageMult").text().as_float(1.f);
		return DifficultyTuning(std::move(tables));
	}

	const DifficultyTuning& DifficultyTuning::Game() {
		static const DifficultyTuning tuning = [] {
			constexpr const char* path = "data/serverdata/difficultytuning/DifficultyTuning.DifficultyTuning.xml";

			pugi::xml_document document;
			if (!document.load_file(path)) {
				std::cout << "Cannot read " << path << std::endl;
				return DifficultyTuning();
			}
			return FromXml(document.child("difficultytuning"));
		}();
		return tuning;
	}

	float DifficultyTuning::GetRatingConversion(uint32_t difficulty) const {
		return Row(mTables.ratingConversions, difficulty, 0.f);
	}

	std::pair<float, float> DifficultyTuning::GetItemLevelRange(uint32_t difficulty) const {
		if (difficulty == 0 || difficulty > mTables.itemLevelRanges.size()) {
			return { 0.f, 0.f };
		}
		return mTables.itemLevelRanges[difficulty - 1];
	}

	uint32_t DifficultyTuning::GetExpectedAvatarLevel(uint32_t difficulty) const {
		if (difficulty == 0 || difficulty > mTables.expectedAvatarLevels.size()) {
			return 0;
		}
		return static_cast<uint32_t>(mTables.expectedAvatarLevels[difficulty - 1]);
	}

	float DifficultyTuning::GetHealthIncrease(uint32_t difficulty) const {
		return Row(mTables.healthIncreases, difficulty, 1.f);
	}

	float DifficultyTuning::GetDamageIncrease(uint32_t difficulty) const {
		return Row(mTables.damageIncreases, difficulty, 1.f);
	}
}
