// Include
#include "game/destructibles.h"

#include "utils/functions.h"

#include <doctest/doctest.h>

#include <pugixml.hpp>

#include <map>
#include <optional>
#include <string>

using namespace Game;

namespace {
	std::string Entry(uint32_t id, const std::string& noun) {
		return "<entry><markerId>" + std::to_string(id) + "</markerId><nounDef>" + noun + "</nounDef>"
			"<pos><x>1</x><y>2</y><z>3</z></pos><scale>1</scale></entry>";
	}

	Markerset Read(const std::string& entries) {
		const std::string xml = "<markerset><markers>" + entries + "</markers><group>objects</group><weight>2</weight></markerset>";
		pugi::xml_document document;
		REQUIRE(document.load_string(xml.c_str()));
		Markerset markerset;
		markerset.Read(document.child("markerset"));
		return markerset;
	}
}

TEST_CASE("the destructibles are the DestructibleOrnament markers; a DEST_ marker of another type or a missing noun is listed") {
	// Noun types as the server data has them: 1-1's Gravitic Regulator (0x13FBB4), a cryos ice crack
	// (nounType 0), a plate the client draws itself (0x2ADB47A), a cryos_3 stalagmite named without DEST_.
	const std::map<uint32_t, uint32_t> types {
		{ utils::hash_id("DEST_prefab_islands_instrument_scitech_3.Noun"), 0x0013FBB4 },
		{ utils::hash_id("DEST_prefab_cryos_ice_crack2.Noun"), 0 },
		{ utils::hash_id("island_plinth.Noun"), 0x02ADB47A },
		{ utils::hash_id("cryos_stalagmite_small_destructible.Noun"), 0x0013FBB4 },
	};
	const NounTypeOf typeOf = [&types](uint32_t id) -> std::optional<uint32_t> {
		const auto it = types.find(id);
		return it != types.end() ? std::optional<uint32_t>(it->second) : std::nullopt;
	};

	const auto variant = Read(Entry(1, "island_plinth.Noun") + Entry(2, "DEST_prefab_islands_instrument_scitech_3.Noun") +
		Entry(3, "DEST_prefab_cryos_ice_crack2.Noun") + Entry(4, "DEST_scaldron_plant_small_3.Noun") + Entry(5, "Decal.Noun"));
	const auto objects = Read(Entry(6, "cryos_stalagmite_small_destructible.Noun") + Entry(7, "DEST_scaldron_plant_small_3.Noun"));

	const auto selection = SelectDestructibles({ { "variant", &variant }, { "objects", &objects }, { "absent", nullptr } }, typeOf);
	REQUIRE(selection.create.size() == 2);
	CHECK(selection.create[0].marker->GetId() == 2);
	CHECK(selection.create[0].markerset == "variant");
	CHECK(selection.create[1].marker->GetId() == 6);
	CHECK(selection.create[1].markerset == "objects");
	// The missing noun is counted by name, both times; the plate and the decal are not DEST_ and not listed.
	CHECK(selection.missingNouns == std::map<std::string, size_t> { { "DEST_scaldron_plant_small_3.Noun", 2 } });
	CHECK(selection.otherTypes == std::map<std::string, size_t> { { "DEST_prefab_cryos_ice_crack2.Noun", 1 } });
}
