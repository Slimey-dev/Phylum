
// Include
#include "chainlevels.h"

#include <pugixml.hpp>

#include <array>
#include <cctype>
#include <iostream>

// Game
namespace Game {
	namespace {
		std::string WithoutLevelSuffix(std::string name) {
			constexpr std::string_view suffix = ".Level";
			if (name.size() >= suffix.size()) {
				const auto tail = name.substr(name.size() - suffix.size());
				bool same = true;
				for (size_t i = 0; i < suffix.size(); ++i) {
					same = same && std::tolower(static_cast<unsigned char>(tail[i])) == std::tolower(static_cast<unsigned char>(suffix[i]));
				}
				if (same) {
					name.resize(name.size() - suffix.size());
				}
			}
			return name;
		}

		ChainLevels::Entry Tutorial() {
			ChainLevels::Entry entry;
			entry.index = 0;
			entry.level = std::string(ChainLevels::tutorialLevel);
			return entry;
		}
	}

	ChainLevels ChainLevels::FromXml(const pugi::xml_node& root) {
		ChainLevels table;
		table.mTutorial = Tutorial();
		for (const auto& entry : root.child("ChainLevel").children("entry")) {
			if (table.mEntries.size() >= maxIndex) {
				break;
			}
			Entry read;
			read.index = static_cast<uint32_t>(table.mEntries.size() + 1);
			read.level = WithoutLevelSuffix(entry.child_value("unk1"));
			read.unk2 = entry.child_value("unk2");
			read.unk3 = entry.child_value("unk3");
			read.unk4 = entry.child_value("unk4");
			read.unk5 = entry.child_value("unk5");
			table.mEntries.push_back(std::move(read));
		}
		if (const auto seconds = root.child("unkFloat")) {
			table.mVoteSeconds = seconds.text().as_float(150.f);
		}
		return table;
	}

	ChainLevels ChainLevels::FromText(std::string_view text) {
		pugi::xml_document document;
		if (!document.load_buffer(text.data(), text.size())) {
			ChainLevels empty;
			empty.mTutorial = Tutorial();
			return empty;
		}
		return FromXml(document.child("chainlevels"));
	}

	ChainLevels ChainLevels::Fallback() {
		// The order of ChainLevels.ChainLevels.xml's first 24 entries. Phylum's old table had 6-1 and 6-2
		// the other way round and a tutorial name ("_v2") the data does not have.
		constexpr std::array<std::string_view, 24> names {
			"zelems_1", "zelems_3", "nocturna_4", "nocturna_1",
			"verdanth_1", "verdanth_3", "zelems_2", "zelems_4",
			"cryos_4", "cryos_3", "verdanth_2", "verdanth_4",
			"infinity_2", "infinity_3", "cryos_1", "cryos_2",
			"nocturna_3", "nocturna_2", "infinity_1", "infinity_4",
			"scaldron_2", "scaldron_1", "scaldron_3", "scaldron_4",
		};
		ChainLevels table;
		table.mTutorial = Tutorial();
		for (const auto name : names) {
			Entry entry;
			entry.index = static_cast<uint32_t>(table.mEntries.size() + 1);
			entry.level = std::string(name);
			table.mEntries.push_back(std::move(entry));
		}
		return table;
	}

	const ChainLevels& ChainLevels::Game() {
		static const ChainLevels table = [] {
			constexpr const char* path = "data/serverdata/chainlevels/ChainLevels.ChainLevels.xml";
			pugi::xml_document document;
			if (document.load_file(path)) {
				auto read = FromXml(document.child("chainlevels"));
				if (read.Count() > 0) {
					return read;
				}
			}
			std::cout << "ChainLevels: cannot read " << path << ", using the 24 levels of worlds 1 to 6" << std::endl;
			return Fallback();
		}();
		return table;
	}

	const ChainLevels::Entry* ChainLevels::Find(uint32_t index) const {
		if (index == 0) {
			return &mTutorial;
		}
		if (index <= mEntries.size()) {
			return &mEntries[index - 1];
		}
		return nullptr;
	}

	std::string_view ChainLevels::LevelName(uint32_t index) const {
		const auto* entry = Find(index);
		// An unknown index is "", never a null view: callers take .data() as a C string.
		return entry ? std::string_view(entry->level) : std::string_view("");
	}

	uint32_t ChainLevels::World(uint32_t index) {
		return index == 0 ? 0 : ((index - 1) / 4) + 1;
	}

	uint32_t ChainLevels::Stage(uint32_t index) {
		return index == 0 ? 0 : ((index - 1) % 4) + 1;
	}

	uint32_t ChainLevels::Tier(uint32_t index) {
		return index == 0 ? 0 : ((index - 1) / 24) + 1;
	}
}
