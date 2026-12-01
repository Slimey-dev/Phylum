
#ifndef _GAME_CHAINLEVELS_HEADER
#define _GAME_CHAINLEVELS_HEADER

// Include
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pugi {
	class xml_node;
}

// Game
namespace Game {
	// The campaign's order of levels (docs/campaign.md): the game's own chain table,
	// serverdata/chainlevels/ChainLevels.ChainLevels.xml, 72 entries, entry n being difficulty n (1-1 is
	// 1, 6-4 is 24, 7-1 is 25). The client has the same table (AssetData_Binary.package) and clamps an
	// index to 72 (0x9bd4f0). Index 0 is the tutorial, which the table does not list (INFERRED that the
	// tutorial is index 0, as Phylum always had it).
	class ChainLevels {
		public:
			struct Entry {
				uint32_t index = 0;
				// The level's name without ".Level" (unk1 is "zelems_1.Level").
				std::string level;
				// The optional names an entry carries: unk2/unk3 the ship's camera cinematics (cam_fmv_*),
				// unk4 the epilogue (6-4 only), unk5 a VO event (vo_ship_flow_reinfect_*). INFERRED what
				// each is for; only unk5 is sent (vote data 0x45, docs/campaign.md).
				std::string unk2;
				std::string unk3;
				std::string unk4;
				std::string unk5;
			};

			static constexpr uint32_t maxIndex = 72;
			static constexpr std::string_view tutorialLevel = "Darkspore_Tutorial_cryos_1";

			// The table from the game's XML (its <chainlevels> root); an empty table when it has none.
			static ChainLevels FromXml(const pugi::xml_node& root);
			static ChainLevels FromText(std::string_view text);
			// The 24 levels of worlds 1 to 6 in the data's order, for when the file cannot be read.
			static ChainLevels Fallback();
			// The game's table, read once from the server data (the fallback, with a warning, if missing).
			static const ChainLevels& Game();

			// How many chain entries there are (72 in the game's data), the tutorial not counted.
			size_t Count() const { return mEntries.size(); }
			// The entry of this index: 0 is the tutorial, 1..Count() the chain; nullptr for any other.
			const Entry* Find(uint32_t index) const;
			// Its level's name, empty for an index Find does not know.
			std::string_view LevelName(uint32_t index) const;
			// The countdown the table ends with (unkFloat, 150 in the data). INFERRED that it is the
			// between-levels vote's seconds.
			float GetVoteSeconds() const { return mVoteSeconds; }

			// The client's "%d-%d" (0x9bcc70): world (i-1)/4+1 and stage (i-1)%4+1; 0 for the tutorial.
			static uint32_t World(uint32_t index);
			static uint32_t Stage(uint32_t index);
			// The difficulty tier, 1 for 1..24, 2 for 25..48, 3 for 49..72; 0 for the tutorial. Crossing
			// one is the Warp Drive's (SporeLabsChainLevelSelect 0x0af8dee8).
			static uint32_t Tier(uint32_t index);

		private:
			Entry mTutorial;
			std::vector<Entry> mEntries;
			float mVoteSeconds = 150.f;
	};
}

#endif
