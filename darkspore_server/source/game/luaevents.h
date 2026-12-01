
#ifndef _GAME_LUAEVENTS_HEADER
#define _GAME_LUAEVENTS_HEADER

// Include
#include <cstdint>
#include <map>
#include <optional>
#include <utility>

// Game
namespace Game {
	// A new number for each Lua state's events, never reused, so a task from a state that was torn down
	// (a level change) finds nothing to run.
	uint64_t NextLuaEventGeneration();

	// The callbacks of Lua's AddEvent (a Phylum global: no game script calls it), kept on the game thread.
	// The scheduler's task and the server task it queues carry only {generation, id}, plain numbers, so
	// no Lua reference is ever copied, moved or freed on the scheduler's thread, and a callback of a
	// state that is gone is never called.
	template<typename Callback>
	class LuaEventTable {
		public:
			LuaEventTable() : mGeneration(NextLuaEventGeneration()) {}

			uint64_t Generation() const { return mGeneration; }

			uint32_t Add(Callback callback) {
				const uint32_t id = mNextId++;
				mEntries.emplace(id, Entry { std::move(callback), 0 });
				return id;
			}

			// The scheduler task that will fire it, which Cancel cancels.
			void SetTask(uint32_t id, uint32_t task) {
				if (const auto it = mEntries.find(id); it != mEntries.end()) {
					it->second.task = task;
				}
			}

			// Takes the callback out once: an old generation, an unknown or a cancelled id gives nothing.
			std::optional<Callback> Take(uint64_t generation, uint32_t id) {
				if (generation != mGeneration) {
					return std::nullopt;
				}
				const auto it = mEntries.find(id);
				if (it == mEntries.end()) {
					return std::nullopt;
				}
				auto callback = std::move(it->second.callback);
				mEntries.erase(it);
				return callback;
			}

			// Drops it and gives its scheduler task, if any.
			std::optional<uint32_t> Cancel(uint32_t id) {
				const auto it = mEntries.find(id);
				if (it == mEntries.end()) {
					return std::nullopt;
				}
				const auto task = it->second.task;
				mEntries.erase(it);
				return task;
			}

			// Drops every callback without calling any (before the Lua state closes).
			void Clear() { mEntries.clear(); }
			size_t Size() const { return mEntries.size(); }

		private:
			struct Entry {
				Callback callback;
				uint32_t task = 0;
			};

			std::map<uint32_t, Entry> mEntries;
			uint64_t mGeneration;
			uint32_t mNextId = 1;
	};
}

#endif
