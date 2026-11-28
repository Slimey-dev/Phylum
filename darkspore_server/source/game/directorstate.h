#ifndef _GAME_DIRECTORSTATE_HEADER
#define _GAME_DIRECTORSTATE_HEADER

// Include
#include <cstdint>
#include <vector>

// Game
namespace Game {
	// DirectorStateFields
	// What the client knows of the director: message DirectorState (0x8B), the reflected part of
	// cAIDirector. The client reads it at 0x538ee0 into sim + 0x558 through its reflection reader
	// 0xa1d800. The comments give each field's director offset and the client code that reads it.
	struct DirectorStateFields {
		// Bit 0, +0x0d. A HUD parameter and a telemetry event (0x4e64d0).
		bool bossSpawned = false;
		// Bit 1, +0x0e. Set, the beam-out HUD shows 2 s after mbBossComplete, otherwise 11 s (0x4e2740).
		bool bossHorde = false;
		// Bit 2, +0x0f. A HUD parameter (0x4e64d0).
		bool captainSpawned = false;
		// Bit 3, +0x10. nGameDirector.IsBossDead (0xa05850) and the beam-out HUD (0x4e2740).
		bool bossComplete = false;
		// Bit 4, +0x48c. nGameDirector.IsHordeActive (0xa05ab0).
		bool hordeSpawned = false;
		// Bit 5, +0x14, a tObjID: the client maps it to its own object (0x538d50), an unknown id to 0.
		uint32_t bossId = 0;
		// Bit 6, +0x47c. A HUD parameter read as a float (0x4e64d0). INFERRED: the waves running now.
		int32_t activeHordeWaves = 0;

		bool operator==(const DirectorStateFields&) const = default;
	};

	// The mask bits of DirectorState, in the client's field order (table 0x1171d10).
	namespace DirectorStateBits {
		enum : uint8_t {
			BossSpawned = 1 << 0,
			BossHorde = 1 << 1,
			CaptainSpawned = 1 << 2,
			BossComplete = 1 << 3,
			HordeSpawned = 1 << 4,
			BossId = 1 << 5,
			ActiveHordeWaves = 1 << 6,
			All = 0x7F
		};
	}

	// The message body after the id, as 0xa1d800 reads it: one u8 mask (7 fields, so not a u16),
	// then each field whose bit is set, in field order, little-endian, at its own size (bools one
	// byte, the id and the wave count four). A field not sent keeps its value on the client.
	std::vector<uint8_t> EncodeDirectorState(const DirectorStateFields& fields, uint8_t mask);

	// DirectorStateTracker
	// The server's copy of DirectorState, and which fields changed since the instance last sent it.
	class DirectorStateTracker {
		public:
			const DirectorStateFields& Get() const;

			void SetBossSpawned(bool value);
			void SetBossHorde(bool value);
			void SetCaptainSpawned(bool value);
			void SetBossComplete(bool value);
			void SetHordeSpawned(bool value);
			void SetBossId(uint32_t value);
			void SetActiveHordeWaves(int32_t value);

			// The bits of the fields that changed since the last call, 0 when none did.
			uint8_t TakeChanges();
			bool HasChanges() const;

		private:
			template<typename T>
			void Set(T& field, T value, uint8_t bit);

			DirectorStateFields mFields;
			uint8_t mChanged = 0;
	};
}

#endif
