
#ifndef _UTILS_DBPF_HEADER
#define _UTILS_DBPF_HEADER

// Include
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

// utils
namespace utils {
	// DbpfError
	// Anything wrong with a package: a short file, an index or entry past its end, a bad RefPack stream.
	class DbpfError : public std::runtime_error {
		public:
			using std::runtime_error::runtime_error;
	};

	// DbpfEntry
	// One index entry of a DBPF 3.0 package (the client's .package files).
	struct DbpfEntry {
		uint32_t type = 0;
		uint32_t group = 0;
		uint32_t instance = 0;
		uint32_t offset = 0;
		uint32_t compressedSize = 0; // without the 0x80000000 flag
		uint32_t size = 0;
		uint16_t compression = 0; // 0xffff = RefPack, 0 = stored
	};

	// DbpfPackage
	// Reads a package's index and single entries, read-only. Every read is bounds-checked against the
	// file, the entry and the RefPack header's output size, and anything out of bounds throws
	// DbpfError instead of reading past a buffer.
	class DbpfPackage {
		public:
			// From a file (the file is read whole: AssetData_Binary.package is about 11 MB).
			static DbpfPackage Open(const std::filesystem::path& path);
			// From bytes (tests).
			static DbpfPackage FromBytes(std::vector<uint8_t> bytes);

			const std::vector<DbpfEntry>& Entries() const { return mEntries; }

			// The entry's bytes, RefPack-decompressed when compressed.
			std::vector<uint8_t> Read(const DbpfEntry& entry) const;

		private:
			void ParseIndex();

			std::vector<uint8_t> mBytes;
			std::vector<DbpfEntry> mEntries;
	};

	// RefPack (QFS) decompression, as the Spore engine stores package entries. Throws DbpfError on a
	// stream that reads past its input or writes past the size its header gives.
	std::vector<uint8_t> RefPackDecompress(const uint8_t* data, size_t size);
}

#endif
