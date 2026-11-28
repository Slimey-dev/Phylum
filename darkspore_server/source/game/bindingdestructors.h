#ifndef _GAME_BINDINGDESTRUCTORS_HEADER
#define _GAME_BINDINGDESTRUCTORS_HEADER

// Include
#include <string>
#include <vector>

struct lua_State;

// Game
namespace Game {
	// Finds C++ bindings that share one destructor but hold different state.
	// sol2 3.3.1 names a stateful lambda's metatable by its enclosing function and its signature only.
	// Two such lambdas in one function get one metatable, and the first one's destructor runs on both
	// when the state closes. That is safe only when they hold the same bytes, such as just `this`.
	struct BindingState {
		// "nGameObject.MakeElite"
		std::string name;
		// The userdata sol2 holds the lambda in, with its alignment slack.
		size_t size = 0;

		bool operator==(const BindingState&) const = default;
	};

	// Walks the globals and every table in them, and groups each C function's full-userdata upvalues by
	// their metatable. Returns each group whose userdata differ in size, sorted by name: the sign of two
	// lambda types under one destructor. Same-sized ones may be different types too, which this misses.
	std::vector<std::vector<BindingState>> SharedBindingDestructors(lua_State* L);

	// "nGameObject.MakeElite 23, nPlayer.HasBeatenThisLevel 15"
	std::string DescribeBindings(const std::vector<BindingState>& group);
}

#endif
