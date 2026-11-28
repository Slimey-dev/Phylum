#ifndef _GAME_OBJECTIVEPACKETS_HEADER
#define _GAME_OBJECTIVEPACKETS_HEADER

// Include
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Game
namespace Game {
	// ObjectiveRecord
	// One objective as the client keeps it, and as every objective packet carries it: 56 bytes on the
	// wire (reader 0x537aa0, record copy 0x537580). The client stores the states as u32 at record+4+4p
	// and the data at record+0x14+12p+4i, but reads them from these packed bytes.
	struct ObjectiveRecord {
		static constexpr size_t players = 4;
		static constexpr size_t slots = 3;
		static constexpr size_t wireSize = 4 + players + players * slots * 4;

		// The hash of the objective's registered name.
		uint32_t id = 0;
		// nObjectiveStatus per player 0-3: 0 in progress, 1 failed, 2 bronze, 3 silver, 4 gold.
		std::array<uint8_t, players> state {};
		// data[player][slot], player-major. A slot holds an int, a float's bits or an id, as the
		// script wrote it; the HUD's text tokens decide how to read it (0x518db0).
		std::array<std::array<int32_t, slots>, players> data {};
	};

	// ObjectiveUpdate
	// One ObjectiveUpdated (0xB8): a change to one player's part of a record (reader 0x536da0).
	struct ObjectiveUpdate {
		uint32_t id = 0;
		// 0-3, or allPlayers for all four. The client does not check it: 4 to 254 write outside the record.
		uint8_t player = 0;
		uint8_t state = 0;
		// Played when show is set and it is not 0 (0x5194d0 -> 0x4e1460).
		uint32_t voiceover = 0;
		// Pops the objective notification for the local player (or all) and plays the voiceover.
		bool show = false;
		// That player's three slots; with allPlayers the client copies them to all four.
		std::array<int32_t, ObjectiveRecord::slots> data {};
	};

	// MedalCounts
	// How many gold, silver and bronze objectives each player 0-3 won on the level. The cash-out sends
	// them (0x4499d0), and so do ObjectivesComplete's result bytes, for the vote's end-of-level panel.
	struct MedalCounts {
		std::array<uint32_t, ObjectiveRecord::players> gold {};
		std::array<uint32_t, ObjectiveRecord::players> silver {};
		std::array<uint32_t, ObjectiveRecord::players> bronze {};

		// From the records' states. A group objective's medal is player 0's for every player (0x43ed00);
		// groupObjective(id) says which records are group objectives.
		static MedalCounts Count(const std::vector<ObjectiveRecord>& records, const std::function<bool(uint32_t)>& groupObjective);
	};

	// ObjectivePackets
	// The bytes after the message id of the four objective packets, exactly as the client reads them.
	// Every field is a little-endian raw copy (0xa87bf0).
	namespace ObjectivePackets {
		constexpr uint8_t allPlayers = 0xFF;
		constexpr size_t updateSize = 23;
		// The four result bytes per player that end ObjectivesComplete (stored at list+0x454..0x46c).
		constexpr size_t resultBytes = 16;
		constexpr size_t resultBytesPerPlayer = 4;

		// ObjectivesInitForLevel 0xB7 (0x537aa0): u8 count, then the records. The client clears its
		// list first (0x518d20). More than 255 records cannot be counted, so they are left out.
		std::vector<uint8_t> InitForLevel(const std::vector<ObjectiveRecord>& records);

		// ObjectiveAdd 0xCA (0x537bf0): one record, appended.
		std::vector<uint8_t> Add(const ObjectiveRecord& record);

		// ObjectiveUpdated 0xB8 (0x536da0): 23 bytes. Empty for a player byte the client would write
		// outside the record with (4 to 254): such an update must not be sent.
		std::vector<uint8_t> Updated(const ObjectiveUpdate& update);

		// ObjectivesComplete 0xB9 (0x536ee0): u8 count, the records, then four bytes per player 0-3.
		// The client replaces each record with the same id and stops reading at an id it does not have.
		// The client stores a player's bytes at list+0x454+4p (a u32), +0x464+p, +0x468+p and +0x46c+p.
		// The vote's end-of-level panel (0x43ed00, PlanetResults' RequestLevelResults) shows the last
		// three as that player's three medal columns (reads at 0x43f7e5, 0x43f872, 0x43f8fc). The first
		// has no reader found and is sent as 0. INFERRED: the three are gold, silver and bronze, the order
		// in which the same panel gives the level's own totals (0x43fc3e, 0x43fcb2, 0x43fd28). A count
		// past 255 is sent as 255.
		std::vector<uint8_t> Complete(const std::vector<ObjectiveRecord>& records, const MedalCounts& medals = {});

		// One record's 56 bytes, appended to bytes.
		void AppendRecord(std::vector<uint8_t>& bytes, const ObjectiveRecord& record);
	}
}

#endif
