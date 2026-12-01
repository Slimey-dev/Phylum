
#ifndef _GAME_MARKERSETROLL_HEADER
#define _GAME_MARKERSETROLL_HEADER

// Include
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// Game
namespace Game {
	// The client's own choice of a level's variant markersets (MARKERSET_CLIENT_ROLL, docs/level-objects.md).
	// The client loads every markerset of group "none" and rolls one of each other group itself, from the
	// seed GamePrepareForStart gives it (0x9bdbb0 stores it at sim+0x7490, 0x9d6720 passes it to 0x9d6340).
	// The server must make the same choice, or it creates obelisks, machines, spawn points and hordes of
	// variants the client does not show. The rules below are my reading of 0x9d6340 and the functions it
	// calls; the expected picks in tests/markersetroll_test.cpp come from an independent reproduction that
	// reads the client's own Level and Markerset assets (notes5/machines/tools/roll_all.py). Not yet seen
	// in game (INFERRED until a play test shows the 1-1 plates with their machines).
	// INFERRED too: that the client's debug override is unset in normal play. 0x9d6340 first asks 0x9d4580,
	// which reads app property 0x99a6aa9 (at 0x9d4591); when that names a group other than "none", the
	// client loads every markerset of that group and of "none" and rolls nothing (0x9d6411-0x9d642c).

	// GamePrepareForStart's third field: the condition mask the client tests each markerset's conditions
	// against (0x9d6340's fourth argument). No shipped markerset has a condition (checked for every level,
	// notes5/machines/roll_all.txt), so it changes nothing today.
	constexpr uint32_t variantMarkersetMask = 1;

	// ClientVariantRandom
	// The generator 0x9d6340 keeps on its stack for the roll: seeded by 0xae5280 (0 becomes 0xaaaaaaaa;
	// 0xffffffff would take the processor's time stamp, which the server cannot follow and never sends),
	// one draw per group by 0xae52a0: the state is multiplied by 0x278dde6d (mod 2^32), and the draw is the
	// state as a signed 32-bit number times 2^-32 plus 0.5, or 0 if that reaches 1.
	class ClientVariantRandom {
		public:
			explicit ClientVariantRandom(uint32_t seed);

			// The next draw, in [0, 1). The client keeps it as a double (0x9d65ad stores it with fstp qword).
			double Next();

			uint32_t GetState() const { return mState; }

		private:
			uint32_t mState;
	};

	// VariantEntry
	// One markerset the Level lists, as the roll sees it. The client takes the group and weight from the
	// markerset asset (+0x08, the group's hash, and +0x18); the server data carries the same values on the
	// Level's entries (scripts/serverdata_fix.py writes them from the client's assets; compared for every
	// level in notes5/machines/roll_all.txt).
	struct VariantEntry {
		std::string name;
		std::string group;
		float weight = 1.f;
		// Condition numbers (markerset +0x20/+0x24); the markerset is skipped unless the mask has each
		// one's bit. The server data has none.
		std::vector<uint32_t> conditions;
	};

	// VariantGroupRoll
	// What the roll did for one group, in the order the client rolls them.
	struct VariantGroupRoll {
		std::string group;
		uint32_t groupHash = 0;
		double draw = 0.0;
		// The chosen markerset's name; empty when none was (a group whose weights add up to 0).
		std::string chosen;
	};

	// VariantRoll
	struct VariantRoll {
		// Every markerset of group "none", in the Level's order, then the one chosen in each group, in the
		// order the groups were rolled.
		std::vector<std::string> markersets;
		std::vector<VariantGroupRoll> groups;
	};

	// Whether the client loads a markerset of this group at once rather than rolling it: group "none"
	// (any case: the client compares the group's lowercase FNV hash with 0x2ca33bdb). An empty group, which
	// only infinity_4_plants has (a markerset absent from the server data and the client's packages), is
	// taken as "none", as the server always did (INFERRED: the client has no asset to read its group from).
	bool IsUnrolledVariantGroup(const std::string& group);

	// The index of the entry one draw picks among a group's weights, in their Level order, or nothing:
	// the weights are normalised in single precision (each times 1 / their sum, 0x9d64ee-0x9d6570), sorted
	// ascending by normalised weight with ties kept in order (0x9d57a0: an insertion sort for groups of up
	// to 28, comparator 0x9d2c00), and the first whose running sum reaches the draw is taken (0x9d65e1-
	// 0x9d65f6: the sum is kept as a float, each new sum compared before rounding). A group whose weights
	// add up to 0 gives nothing (the normalised weights are not numbers, and no compare holds).
	std::optional<size_t> PickVariant(const std::vector<float>& weights, double draw);

	// The client's whole roll for a level: entries in the Level's order, the seed and mask GamePrepareForStart
	// sends. The groups are rolled in ascending order of their unsigned FNV hash (a map keyed by the hash,
	// 0x9d6280), one draw each.
	VariantRoll RollClientVariants(const std::vector<VariantEntry>& entries, uint32_t seed, uint32_t mask = variantMarkersetMask);

	// The markersets the client loads, as far as the server can know them: what the level's destructibles
	// are made from (LEVEL_DESTRUCTIBLES), since the client draws the island plates of those it loads. With
	// the client's roll (clientRoll, MARKERSET_CLIENT_ROLL), RollClientVariants' markersets. Without it the
	// server cannot tell which variants the client drew, so only those of group "none", which the client
	// always loads. DIRECTOR_FORCE_MARKERSETS does not enter: the client draws its own roll whatever the
	// server forces for its own objects.
	std::vector<std::string> ClientDrawnMarkersets(const std::vector<VariantEntry>& entries, uint32_t seed, uint32_t mask, bool clientRoll);

	// A level's variant seed for one attempt, from 1: FNV-1 (lowercase) of "<level>_ai_<attempt>.Markerset".
	// Attempt 1 is the seed Phylum has always sent (ChainVoteData::GetMarkerSet), a name no file has.
	uint32_t LevelVariantSeed(const std::string& level, uint32_t attempt);

	// HordeSeed
	// HORDE_EVERY_LEVEL: the seed GamePrepareForStart sends so that the client's roll draws a horde.
	struct HordeSeed {
		uint32_t seed = 0;
		uint32_t attempt = 0;
		// The drawn markerset `hasHorde` accepted.
		std::string horde;
	};

	// The first attempt, from 1 to maxAttempts, whose roll draws a markerset that hasHorde accepts, or
	// nothing when none does (the tutorial has no horde group). The server's own pick follows the seed
	// (Instance::ChooseMarkersets), so the server's horde is the one whose scenery the client loads. Every
	// campaign level finds one by attempt 7 (notes6/hordes/seeds.txt, from the client's own assets).
	std::optional<HordeSeed> PickHordeSeed(const std::vector<VariantEntry>& entries, const std::string& level,
		const std::function<bool(const std::string&)>& hasHorde, uint32_t maxAttempts = 64, uint32_t mask = variantMarkersetMask);
}

#endif
