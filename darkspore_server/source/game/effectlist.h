#ifndef _GAME_EFFECTLIST_HEADER
#define _GAME_EFFECTLIST_HEADER

// Include
#include <cstdint>
#include <map>
#include <vector>

// Game
namespace Game {
	// EffectList
	class EffectList {
		public:
			// The client keeps a server effect's slot only for indexes 1..16 (0x506d90 writes its slot
			// table at object+0xc8 for those alone, and ignores a remove of any other index), and uses
			// 17..20 for its own effects (0x4d5600, 0x4f6da0). So an index past 16 would play and could
			// never be removed.
			static constexpr uint8_t maxIndexes = 16;

			// The new copy's index. With all 16 held, an old copy is dropped to make room and its index
			// reused: `evicted` gets that index (else 0) and `evictedEffect` its effect, and the caller
			// sends its remove first, since the client's add overwrites a slot without stopping what was
			// in it. Which copy goes is the server's choice (INFERRED, retail not confirmed): the oldest
			// copy of an effect held more than once, else the oldest copy of all. Scripts that leak a
			// handle (SecurityTeleporter's powerdown, overwritten on each lock) pile up copies of one
			// effect, so they lose those first, and a lone long-held aura or state effect last.
			// The dropped copy's handle goes stale: a script that still holds it and later removes it by
			// index removes the new copy at that index instead (an index carries no generation, as the
			// client knows only the index). Only an object with more than 16 effects held is exposed.
			uint8_t Add(uint32_t effect, uint8_t* evicted = nullptr, uint32_t* evictedEffect = nullptr);
			uint8_t Remove(uint32_t effect);
			bool RemoveByIndex(uint8_t index);

		private:
			uint8_t GetOpenIndex();
			void FreeIndex(uint8_t index);
			uint32_t EffectAt(uint8_t index) const;
			uint8_t ChooseEviction() const;

		private:
			std::map<uint32_t, std::vector<uint8_t>> mIndexesByEffect;

			std::vector<uint8_t> mOpenIndexes;
			std::vector<uint8_t> mUsedIndexes;
			// The held indexes, oldest copy first.
			std::vector<uint8_t> mAddOrder;
	};
}

#endif
