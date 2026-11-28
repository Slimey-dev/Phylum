// Include
#include "directortuning.h"
#include "orbdrops.h"

#include <pugixml.hpp>

#include <algorithm>
#include <iostream>

// Game
namespace Game {
	namespace {
		template<typename T>
		T AtDifficulty(const std::vector<T>& table, uint32_t difficulty) {
			if (table.empty()) {
				return T {};
			}
			const size_t index = std::min<size_t>(difficulty > 0 ? difficulty - 1 : 0, table.size() - 1);
			return table[index];
		}
	}

	DirectorTuning::DirectorTuning(std::vector<float> orbDifficultyScale, std::vector<int32_t> hordeDifficultyWave)
		: mOrbDifficultyScale(std::move(orbDifficultyScale)), mHordeDifficultyWave(std::move(hordeDifficultyWave)) {}

	DirectorTuning DirectorTuning::FromXml(const pugi::xml_node& root) {
		// The export swapped the names: the first table is OrbDifficultyScale, the second
		// HordeDifficultyWave. Each value sits one level deeper: <entry><entry>4</entry></entry>.
		// Read by position, so a repaired export with the right names reads the same.
		std::vector<pugi::xml_node> tables;
		for (const auto& child : root.children()) {
			if (child.type() == pugi::node_element) {
				tables.push_back(child);
			}
		}

		std::vector<float> orbs;
		std::vector<int32_t> waves;
		if (tables.size() > 0) {
			for (const auto& entry : tables[0].children("entry")) {
				orbs.push_back(entry.child("entry").text().as_float());
			}
		}
		if (tables.size() > 1) {
			for (const auto& entry : tables[1].children("entry")) {
				waves.push_back(entry.child("entry").text().as_int());
			}
		}
		return DirectorTuning(std::move(orbs), std::move(waves));
	}

	const DirectorTuning& DirectorTuning::Game() {
		static const DirectorTuning tuning = [] {
			constexpr const char* path = "data/serverdata/directortuning/DirectorTuning.DirectorTuning.xml";

			pugi::xml_document document;
			if (!document.load_file(path)) {
				std::cout << "Cannot read " << path << std::endl;
				return DirectorTuning();
			}
			return FromXml(document.child("directortuning"));
		}();
		return tuning;
	}

	int32_t DirectorTuning::GetHordeWaves(uint32_t difficulty) const {
		return AtDifficulty(mHordeDifficultyWave, difficulty);
	}

	float DirectorTuning::GetOrbDifficultyScale(uint32_t difficulty) const {
		return AtDifficulty(mOrbDifficultyScale, difficulty);
	}

	float DirectorTuning::GetOrbScale(uint32_t difficulty) const {
		return OrbScaleAt(mOrbDifficultyScale, difficulty);
	}
}
