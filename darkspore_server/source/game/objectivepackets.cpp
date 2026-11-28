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

		std::vector<uint8_t> Complete(const std::vector<ObjectiveRecord>& records, const MedalCounts& medals) {
			const auto byte = [](uint32_t count) {
				return static_cast<uint8_t>(std::min<uint32_t>(count, 0xFF));
			};
			auto bytes = InitForLevel(records);
			bytes.reserve(bytes.size() + resultBytes);
			for (size_t player = 0; player < ObjectiveRecord::players; ++player) {
				bytes.push_back(0);
				bytes.push_back(byte(medals.gold[player]));
				bytes.push_back(byte(medals.silver[player]));
				bytes.push_back(byte(medals.bronze[player]));
			}
			return bytes;
		}
	}

	MedalCounts MedalCounts::Count(const std::vector<ObjectiveRecord>& records, const std::function<bool(uint32_t)>& groupObjective) {
		// nObjectiveStatus: 2 bronze, 3 silver, 4 gold.
		constexpr uint8_t bronzeState = 2;
		constexpr uint8_t silverState = 3;
		constexpr uint8_t goldState = 4;

		MedalCounts counts;
		for (const auto& record : records) {
			const bool group = groupObjective && groupObjective(record.id);
			for (size_t player = 0; player < ObjectiveRecord::players; ++player) {
				switch (record.state[group ? 0 : player]) {
					case goldState: ++counts.gold[player]; break;
					case silverState: ++counts.silver[player]; break;
					case bronzeState: ++counts.bronze[player]; break;
					default: break;
				}
			}
		}
		return counts;
	}
}
