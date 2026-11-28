#ifndef _GAME_HASHEDNAMES_HEADER
#define _GAME_HASHEDNAMES_HEADER

// Include
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Game
namespace Game {
	// The export files many assets under the hash of their name (noun/0xFC016279.Noun.xml is
	// ZelemSpecialHaster_Captain.Noun: 0xFC016279 is utils::hash_id("ZelemSpecialHaster_Captain")).
	// The client and the data know them by name, so the server must too. These find the name.

	// The hash a file stem is filed under ("0xFC016279.Noun" gives 0xFC016279), nothing for a stem
	// that does not start with 0x and eight hex digits.
	std::optional<uint32_t> HashOfFileStem(std::string_view stem);

	// The name without its type: "ZelemSpecialHaster_Captain.NonPlayerClass" gives
	// "ZelemSpecialHaster_Captain".
	std::string_view NameWithoutType(std::string_view name);

	// A hash-named noun's own name, from the NPC class it names: the class's name with .Noun, if
	// that name hashes to the file's hash. Nothing otherwise, so a noun is never given an id the
	// client does not know (183 of the 195 hash-named nouns are found this way).
	std::optional<std::string> HashedNounName(std::string_view fileStem, std::string_view npcClassName);
}

#endif
