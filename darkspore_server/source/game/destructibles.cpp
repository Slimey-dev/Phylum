
// Include
#include "destructibles.h"

#include <algorithm>
#include <cctype>

// Game
namespace Game {
	namespace {
		bool NamedDest(const std::string& noun) {
			return noun.size() >= 5 && std::equal(noun.begin(), noun.begin() + 5, "dest_", [](char a, char b) {
				return std::tolower(static_cast<unsigned char>(a)) == b;
			});
		}
	}

	DestructibleSelection SelectDestructibles(const std::vector<std::pair<std::string, const Markerset*>>& markersets, const NounTypeOf& typeOf) {
		DestructibleSelection selection;
		for (const auto& [name, markerset] : markersets) {
			if (!markerset) {
				continue;
			}
			for (const auto& marker : markerset->GetMarkers()) {
				if (!marker) {
					continue;
				}
				const auto type = typeOf(marker->GetNoun());
				if (type && *type == destructibleNounType) {
					selection.create.push_back({ marker, name });
				} else if (NamedDest(marker->GetNounName())) {
					auto& tally = type ? selection.otherTypes : selection.missingNouns;
					++tally[marker->GetNounName()];
				}
			}
		}
		return selection;
	}
}
