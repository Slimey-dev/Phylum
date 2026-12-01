// Include
#include "game/luaevents.h"

#include <doctest/doctest.h>

#include <functional>
#include <set>

using namespace Game;

TEST_CASE("LuaEventTable fires once, cancels, clears and ignores old generations") {
	int calls = 0;
	LuaEventTable<std::function<void()>> table;
	const auto first = table.Add([&calls] { ++calls; });
	table.SetTask(first, 77);

	// Fire runs once.
	if (auto callback = table.Take(table.Generation(), first)) {
		(*callback)();
	}
	CHECK(calls == 1);
	CHECK_FALSE(table.Take(table.Generation(), first).has_value());
	CHECK(calls == 1);

	// Cancel before it fires: nothing runs, and its task comes back to be cancelled.
	const auto second = table.Add([&calls] { ++calls; });
	table.SetTask(second, 88);
	CHECK(table.Cancel(second) == 88u);
	CHECK_FALSE(table.Take(table.Generation(), second).has_value());
	CHECK_FALSE(table.Cancel(second).has_value());
	CHECK(calls == 1);

	// An old generation is a no-op, and the entry stays for its own generation.
	const auto third = table.Add([&calls] { ++calls; });
	CHECK_FALSE(table.Take(table.Generation() + 1, third).has_value());
	CHECK(table.Size() == 1);

	// Clear drops everything and calls nothing.
	table.Clear();
	CHECK(table.Size() == 0);
	CHECK_FALSE(table.Take(table.Generation(), third).has_value());
	CHECK(calls == 1);
}

TEST_CASE("LuaEventTable ids are unique and each table has its own generation") {
	LuaEventTable<int> a;
	LuaEventTable<int> b;
	CHECK(a.Generation() != b.Generation());
	std::set<uint32_t> ids;
	for (int i = 0; i < 100; ++i) {
		ids.insert(a.Add(i));
	}
	CHECK(ids.size() == 100);
	CHECK(ids.count(0) == 0);
}
