// Include
#include "hashednames.h"

#include "utils/functions.h"

#include <charconv>

// Game
namespace Game {
	std::optional<uint32_t> HashOfFileStem(std::string_view stem) {
		constexpr size_t hexDigits = 8;
		if (stem.size() < 2 + hexDigits || stem[0] != '0' || (stem[1] != 'x' && stem[1] != 'X')) {
			return std::nullopt;
		}
		if (stem.size() > 2 + hexDigits && stem[2 + hexDigits] != '.') {
			return std::nullopt;
		}

		uint32_t hash = 0;
		const char* first = stem.data() + 2;
		const char* last = first + hexDigits;
		const auto [end, error] = std::from_chars(first, last, hash, 16);
		if (error != std::errc() || end != last) {
			return std::nullopt;
		}
		return hash;
	}

	std::string_view NameWithoutType(std::string_view name) {
		const auto dot = name.rfind('.');
		return dot == std::string_view::npos ? name : name.substr(0, dot);
	}

	std::optional<std::string> HashedNounName(std::string_view fileStem, std::string_view npcClassName) {
		const auto hash = HashOfFileStem(fileStem);
		if (!hash || npcClassName.empty()) {
			return std::nullopt;
		}

		const std::string name(NameWithoutType(npcClassName));
		if (name.empty() || utils::hash_id(name) != *hash) {
			return std::nullopt;
		}
		return name + ".Noun";
	}
}
