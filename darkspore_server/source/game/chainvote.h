
#ifndef _GAME_CHAINVOTE_HEADER
#define _GAME_CHAINVOTE_HEADER

// Include
#include <array>
#include <cstddef>
#include <cstdint>

// Game
namespace Game {
	// The chain vote's data, ChainVoteGMSMsgs 0xA9 subtype 0: 0x151 bytes, as the client reads them
	// (0x449090 reads it once per vote state, 0x527dd0 fills the planet screen from it, 0x43e9a0 the
	// end-of-level panel from +0x4d). docs/campaign.md has the table. Written whole (zeros where nothing
	// is known), so no stale stream memory goes out, as RakNet never zeroes a stream's new space.
	// Only with CHAIN_CONTINUE on; with it off RakNet::ChainVoteData writes base4's bytes as before.
	struct ChainVoteResultRow {
		uint8_t playerIndex = 0;
		uint32_t kills = 0;
		uint32_t unknown = 0;
		float damageDealt = 0.f;
		float damageTaken = 0.f;
		float healingDone = 0.f;
		float healingReceived = 0.f;
	};

	struct ChainVoteFields {
		static constexpr size_t size = 0x151;

		// 0x00: the level the vote is for (the next one after a won level), its id hash("<name>.Level").
		uint32_t nextLevel = 0;
		// 0x04: its chain index 1..72 ("%d-%d" through 0x9bcc70, the VO test, the demo cap).
		uint32_t nextIndex = 0;
		// 0x08: star level (INFERRED 0: no star mode).
		uint32_t starLevel = 0;
		// 0x0C: the countdown's start in seconds; subtype 1 overwrites it (0x449290).
		float seconds = 0.f;
		// 0x10: levels won in this chain run. 0 is the first planet (InitForFirstPlanet), above it the
		// end-of-level panel and InitForNewPlanet.
		uint8_t won = 0;
		// 0x11: the six enemy nouns, SetNPCData and the preload.
		std::array<uint32_t, 6> enemyNouns {};
		// 0x29: two more nouns, preload only: the level's leader (boss or captain) and planet agent.
		std::array<uint32_t, 2> preload {};
		// 0x39: the ship camera cinematic of the planet-room move, 0xD9 its override (INFERRED meaning;
		// always 0, as Phylum always sent). 0x3D..0x44 and 0xDD..0xE4 are not read by the vote's
		// handlers; they keep the hashes Phylum always put there.
		uint32_t camera = 0;
		uint32_t cameraOverride = 0;
		uint32_t unreadCamera = 0;
		uint32_t unreadCameraOverride = 0;
		// 0x45: a VO event, played when the local player's progress is the index - 1 (INFERRED: the
		// ChainLevels entry's vo_ship_flow_reinfect_*).
		uint32_t voiceOver = 0;
		// 0x49: the chain cap. The client allows Continue only when cap > won or cap == 5 (0x52971a).
		uint32_t chainCap = 0;
		// 0x4D..: the results block, written only after a won level (won > 0).
		uint32_t resultsIndex = 0;
		std::array<uint32_t, 4> dna {};
		std::array<uint32_t, 4> xp {};
		std::array<ChainVoteResultRow, 4> rows {};
		// 0xE9: the level just finished (the vote's lastPlanetName, 0x529301); before a run, the level.
		uint32_t finishedLevel = 0;
	};

	std::array<uint8_t, ChainVoteFields::size> WriteChainVote(const ChainVoteFields& fields);

	// The client's rule (0x52971a): Continue is disabled and "SHIP ENGINE UPGRADE REQUIRED" shown when
	// this holds (the demo's own cap aside, which does not apply to grant_all_access accounts).
	constexpr bool ClientForcesCashOut(uint32_t chainCap, uint8_t won) {
		return !(chainCap > won || chainCap == 5);
	}
}

#endif
