// Include
#include "objectivepackets.h"

#include <algorithm>

// Game
namespace Game {
	namespace {
		void AppendU32(std::vector<uint8_t>& bytes, uint32_t value) {
			for (int shift = 0; shift < 32; shift += 8) {
				bytes.push_back(static_cast<uint8_t>(value >> shift));
			}
		}

		void AppendI32(std::vector<uint8_t>& bytes, int32_t value) {
			AppendU32(bytes, static_cast<uint32_t>(value));
		}

		// Records past 255 cannot be counted in the u8 the client reads first.
		size_t Countable(const std::vector<ObjectiveRecord>& records) {
			return std::min<size_t>(records.size(), 0xFF);
		}
	}

	namespace ObjectivePackets {
		void AppendRecord(std::vector<uint8_t>& bytes, const ObjectiveRecord& record) {
			AppendU32(bytes, record.id);
			for (const auto state : record.state) {
				bytes.push_back(state);
			}
			for (const auto& player : record.data) {
				for (const auto value : player) {
					AppendI32(bytes, value);
				}
			}
		}

		std::vector<uint8_t> InitForLevel(const std::vector<ObjectiveRecord>& records) {
			const auto count = Countable(records);
			std::vector<uint8_t> bytes;
			bytes.reserve(1 + count * ObjectiveRecord::wireSize);
			bytes.push_back(static_cast<uint8_t>(count));
			for (size_t i = 0; i < count; ++i) {
				AppendRecord(bytes, records[i]);
			}
			return bytes;
		}

		std::vector<uint8_t> Add(const ObjectiveRecord& record) {
			std::vector<uint8_t> bytes;
			bytes.reserve(ObjectiveRecord::wireSize);
			AppendRecord(bytes, record);
			return bytes;
		}

		std::vector<uint8_t> Updated(const ObjectiveUpdate& update) {
			if (update.player >= ObjectiveRecord::players && update.player != allPlayers) {
				return {};
			}

			std::vector<uint8_t> bytes;
			bytes.reserve(updateSize);
			AppendU32(bytes, update.id);
			bytes.push_back(update.player);
			bytes.push_back(update.state);
			AppendU32(bytes, update.voiceover);
			bytes.push_back(update.show ? 1 : 0);
			for (const auto value : update.data) {
				AppendI32(bytes, value);
			}
			return bytes;
		}

		std::vector<uint8_t> Complete(const std::vector<ObjectiveRecord>& records) {
			auto bytes = InitForLevel(records);
			bytes.insert(bytes.end(), resultBytes, 0);
			return bytes;
		}
	}
}
