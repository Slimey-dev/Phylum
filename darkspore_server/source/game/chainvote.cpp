// Include
#include "chainvote.h"

#include <cstring>

// Game
namespace Game {
	namespace {
		class Writer {
			public:
				explicit Writer(std::array<uint8_t, ChainVoteFields::size>& bytes) : mBytes(bytes) {}

				template<typename T>
				void At(size_t offset, T value) {
					if (offset + sizeof(T) > mBytes.size()) {
						return;
					}
					std::memcpy(mBytes.data() + offset, &value, sizeof(T));
				}

			private:
				std::array<uint8_t, ChainVoteFields::size>& mBytes;
		};
	}

	std::array<uint8_t, ChainVoteFields::size> WriteChainVote(const ChainVoteFields& fields) {
		std::array<uint8_t, ChainVoteFields::size> bytes {};
		Writer out(bytes);

		out.At<uint32_t>(0x00, fields.nextLevel);
		out.At<uint32_t>(0x04, fields.nextIndex);
		out.At<uint32_t>(0x08, fields.starLevel);
		out.At<float>(0x0C, fields.seconds);
		out.At<uint8_t>(0x10, fields.won);
		for (size_t i = 0; i < fields.enemyNouns.size(); ++i) {
			out.At<uint32_t>(0x11 + 4 * i, fields.enemyNouns[i]);
		}
		for (size_t i = 0; i < fields.preload.size(); ++i) {
			out.At<uint32_t>(0x29 + 4 * i, fields.preload[i]);
		}

		out.At<uint32_t>(0x39, fields.camera);
		out.At<uint32_t>(0x3D, fields.unreadCamera);
		out.At<uint32_t>(0x41, fields.unreadCamera);
		out.At<uint32_t>(0x45, fields.voiceOver);
		out.At<uint32_t>(0x49, fields.chainCap);

		if (fields.won > 0) {
			// 0x4D a u32 Phylum always sent as 0, 0x51 the finished index, 0x55 DNA and 0x65 XP per
			// player, then the rows at 0x75 + 0x19p (index first: 0x43e9a0's loop at 0x43ec90).
			out.At<uint32_t>(0x4D, 0);
			out.At<uint32_t>(0x51, fields.resultsIndex);
			for (size_t i = 0; i < 4; ++i) {
				out.At<uint32_t>(0x55 + 4 * i, fields.dna[i]);
				out.At<uint32_t>(0x65 + 4 * i, fields.xp[i]);
			}
			for (size_t p = 0; p < fields.rows.size(); ++p) {
				const auto& row = fields.rows[p];
				const size_t at = 0x75 + 0x19 * p;
				out.At<uint8_t>(at, row.playerIndex);
				out.At<uint32_t>(at + 0x01, row.kills);
				out.At<uint32_t>(at + 0x05, row.unknown);
				out.At<float>(at + 0x09, row.damageDealt);
				out.At<float>(at + 0x0D, row.damageTaken);
				out.At<float>(at + 0x11, row.healingDone);
				out.At<float>(at + 0x15, row.healingReceived);
			}
		}

		out.At<uint32_t>(0xD9, fields.cameraOverride);
		out.At<uint32_t>(0xDD, fields.unreadCameraOverride);
		out.At<uint32_t>(0xE1, fields.unreadCameraOverride);
		out.At<uint32_t>(0xE9, fields.finishedLevel);
		return bytes;
	}
}
