
// Include
#include "gameroster.h"

// Game
namespace Game {
	// GameRoster
	void GameRoster::AddGame(uint32_t id) {
		mGames.try_emplace(id);
	}

	void GameRoster::ForgetGame(uint32_t id) {
		mGames.erase(id);
	}

	bool GameRoster::Has(uint32_t id) const {
		return mGames.contains(id);
	}

	void GameRoster::Join(uint32_t id, int64_t persona) {
		if (auto it = mGames.find(id); it != mGames.end()) {
			it->second.players.insert(persona);
			it->second.joined = true;
		}
	}

	bool GameRoster::Leave(uint32_t id, int64_t persona) {
		auto it = mGames.find(id);
		if (it == mGames.end()) {
			return false;
		}
		const bool wasIn = it->second.players.erase(persona) > 0;
		return wasIn && it->second.players.empty();
	}

	bool GameRoster::HasPlayers(uint32_t id) const {
		return PlayerCount(id) > 0;
	}

	size_t GameRoster::PlayerCount(uint32_t id) const {
		const auto it = mGames.find(id);
		return it != mGames.end() ? it->second.players.size() : 0;
	}

	std::vector<uint32_t> GameRoster::GamesOf(int64_t persona) const {
		std::vector<uint32_t> ids;
		for (const auto& [id, entry] : mGames) {
			if (entry.players.contains(persona)) {
				ids.push_back(id);
			}
		}
		return ids;
	}

	bool GameRoster::WasLeft(uint32_t id) const {
		const auto it = mGames.find(id);
		return it != mGames.end() && it->second.joined && it->second.players.empty();
	}

	std::vector<uint32_t> GameRoster::LeftGames(std::optional<uint32_t> except) const {
		std::vector<uint32_t> ids;
		for (const auto& [id, entry] : mGames) {
			if (entry.joined && entry.players.empty() && (!except || *except != id)) {
				ids.push_back(id);
			}
		}
		return ids;
	}

	// GameClose
	bool GameClose::Ready(bool requested, uint64_t requestedAtMs, uint64_t nowMs, size_t clients, bool handOverCouldCome, uint64_t grace) {
		if (!requested || handOverCouldCome) {
			return false;
		}
		return clients == 0 || nowMs >= requestedAtMs + grace;
	}
}
