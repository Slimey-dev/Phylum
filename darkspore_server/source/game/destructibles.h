
#ifndef _GAME_DESTRUCTIBLES_HEADER
#define _GAME_DESTRUCTIBLES_HEADER

// Include
#include "level.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Game
namespace Game {
	// The level's destructibles (LEVEL_DESTRUCTIBLES, docs/level-objects.md): the markers the client leaves
	// to the server. Its level loader (0x9d6340 -> 0x9d5d40) builds a marker itself only when 0x9d3720 gives
	// it the client side (0x100); a noun of type DestructibleOrnament (0x13FBB4) gets the server side (0x200),
	// so 1-1's Gravitic Regulators and Stabilizers beside the island plates appear only when the server
	// sends their ObjectCreate. Which ones: every marker of that noun type in the markersets the level loads
	// (group "none" and the variants the client rolled).

	// The noun type 0x9d3720 leaves to the server (NounType::DestructibleOrnament).
	constexpr uint32_t destructibleNounType = 0x0013FBB4;

	struct DestructiblePlan {
		MarkerPtr marker;
		std::string markerset;
	};

	struct DestructibleSelection {
		// The markers to make, in markerset and marker order.
		std::vector<DestructiblePlan> create;
		// Markers named DEST_ whose noun the server does not have (scaldron_3's DEST_scaldron_plant_small_3,
		// absent from the client's packages too), by noun name.
		std::map<std::string, size_t> missingNouns;
		// Markers named DEST_ of another noun type, left out: the ice cracks, factory vents and plasma pools
		// have nounType 0 (server side too, by their NPC class, but what they do is not known), and the
		// factory vent without an NPC class is drawn by the client itself.
		std::map<std::string, size_t> otherTypes;
	};

	// The noun type of a noun id, or nothing when the server has no such noun.
	using NounTypeOf = std::function<std::optional<uint32_t>(uint32_t nounId)>;

	DestructibleSelection SelectDestructibles(const std::vector<std::pair<std::string, const Markerset*>>& markersets, const NounTypeOf& typeOf);
}

#endif
