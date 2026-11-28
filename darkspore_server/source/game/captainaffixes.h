#ifndef _GAME_CAPTAINAFFIXES_HEADER
#define _GAME_CAPTAINAFFIXES_HEADER

// Include
#include <cstdint>
#include <string>
#include <vector>

// Game
namespace Game {
	class Lua;
	class NonPlayerClass;
	class Object;

	// CaptainAffixes
	// What makes a spawned creature a captain. The client's SpawnCreature (0x9fe7d0) spawns a class
	// that lists elite affixes (NonPlayerClass + 0x74) as a captain: it applies CaptainCreate.NPCAffix
	// (0xa175f0 -> 0xa17560, which requests the affix's modifier through 0x9e16c0) and keeps the id at
	// director + 0x18. CaptainCreateModifier (modifier_captain_create.lua) then calls
	// nGameObject.MakeElite and requests CaptainModifier, the captain's health and damage bonus.
	class CaptainAffixes {
		public:
			explicit CaptainAffixes(Lua& lua);

			// Whether the class spawns as a captain.
			static bool IsCaptain(const NonPlayerClass& npcClass);

			// The modifiers of the class's elite affixes at a difficulty, in the class's order
			// (Illust the Accelerator: Swift_NPCAffixModifier, Aura_Swift_NPCAffixModifier).
			static std::vector<std::string> AffixModifiers(const NonPlayerClass& npcClass, int32_t difficulty);

			// Puts CaptainCreate.NPCAffix's modifier on a captain the client already knows. Returns
			// the modifier's id, or 0.
			uint32_t StartCaptain(const Object& captain);

			// nGameObject.MakeElite. The client's is a stub, so this is the lost server's, INFERRED:
			// the class's elite affixes, which the client's name plate lists from the modifiers it is
			// sent (0x4e4730 skips CaptainCreate and EliteCreate). Returns how many started.
			size_t MakeElite(const Object& creature, int32_t difficulty);

		private:
			Lua& mLua;
	};
}

#endif
