
// Include
#include "utils/dbpf.h"

#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <vector>

using namespace utils;

namespace {
	void Put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
		if (bytes.size() < offset + 4) {
			bytes.resize(offset + 4);
		}
		for (int i = 0; i < 4; ++i) {
			bytes[offset + i] = static_cast<uint8_t>(value >> (8 * i));
		}
	}

	void Append32(std::vector<uint8_t>& bytes, uint32_t value) {
		Put32(bytes, bytes.size(), value);
	}

	// "abcd" as a literal run, then 8 bytes copied from 4 back: "abcdabcdabcd".
	std::vector<uint8_t> RefPackAbcd(uint32_t claimedSize = 12) {
		return {
			0x10, 0xfb, static_cast<uint8_t>(claimedSize >> 16), static_cast<uint8_t>(claimedSize >> 8), static_cast<uint8_t>(claimedSize),
			0xe0, 'a', 'b', 'c', 'd', // 4 literal bytes
			0x14, 0x03, // no literal, copy 8 from offset 4
			0xfd, 'x', // end, 1 literal byte
		};
	}

	struct TestEntry {
		uint32_t type;
		uint32_t group;
		uint32_t instance;
		std::vector<uint8_t> stored;
		uint32_t size;
		bool compressed;
	};

	// A DBPF 3.0 package: the 0x60 header, the entries' bytes, then the index (flags: 1 = one type for
	// all, 2 = one group for all).
	std::vector<uint8_t> Package(const std::vector<TestEntry>& entries, uint32_t flags) {
		std::vector<uint8_t> bytes(0x60, 0);
		std::memcpy(bytes.data(), "DBPF", 4);
		Put32(bytes, 4, 3);
		std::vector<uint32_t> offsets;
		for (const auto& entry : entries) {
			offsets.push_back(static_cast<uint32_t>(bytes.size()));
			bytes.insert(bytes.end(), entry.stored.begin(), entry.stored.end());
		}
		const auto indexOffset = static_cast<uint32_t>(bytes.size());
		Append32(bytes, flags);
		if (flags & 1) Append32(bytes, entries.front().type);
		if (flags & 2) Append32(bytes, entries.front().group);
		for (size_t i = 0; i < entries.size(); ++i) {
			const auto& entry = entries[i];
			if (!(flags & 1)) Append32(bytes, entry.type);
			if (!(flags & 2)) Append32(bytes, entry.group);
			Append32(bytes, entry.instance);
			Append32(bytes, offsets[i]);
			Append32(bytes, static_cast<uint32_t>(entry.stored.size()) | 0x80000000u);
			Append32(bytes, entry.size);
			Append32(bytes, entry.compressed ? 0x0001ffffu : 0x00010000u);
		}
		Put32(bytes, 0x24, static_cast<uint32_t>(entries.size()));
		Put32(bytes, 0x2c, static_cast<uint32_t>(bytes.size() - indexOffset));
		Put32(bytes, 0x40, indexOffset);
		return bytes;
	}

	std::vector<TestEntry> TwoEntries(uint32_t secondType = 0x1bced3d7) {
		return {
			{ 0x1bced3d7, 0, 0x11, { 1, 2, 3, 4, 5 }, 5, false },
			{ secondType, 0, 0x22, RefPackAbcd(13), 13, true },
		};
	}
}

TEST_CASE("RefPack literal and copy codes give their bytes") {
	const auto packed = RefPackAbcd(13);
	const auto out = RefPackDecompress(packed.data(), packed.size());
	CHECK(std::string(out.begin(), out.end()) == "abcdabcdabcdx");
}

TEST_CASE("a RefPack copy from before the output's start throws") {
	const std::vector<uint8_t> packed = { 0x10, 0xfb, 0, 0, 8, 0x14, 0x03, 0xfc };
	CHECK_THROWS_AS(RefPackDecompress(packed.data(), packed.size()), DbpfError);
}

TEST_CASE("a RefPack copy past its output size throws") {
	const auto packed = RefPackAbcd(6);
	CHECK_THROWS_AS(RefPackDecompress(packed.data(), packed.size()), DbpfError);
}

TEST_CASE("a RefPack literal past the stream end throws") {
	const std::vector<uint8_t> packed = { 0x10, 0xfb, 0, 0, 8, 0xe1, 'a', 'b' };
	CHECK_THROWS_AS(RefPackDecompress(packed.data(), packed.size()), DbpfError);
}

TEST_CASE("a package with per-entry types reads a stored and a RefPack entry") {
	const auto package = DbpfPackage::FromBytes(Package(TwoEntries(0x447dc2e5), 0));
	REQUIRE(package.Entries().size() == 2);
	CHECK(package.Entries()[0].type == 0x1bced3d7);
	CHECK(package.Entries()[1].type == 0x447dc2e5);
	CHECK(package.Entries()[1].instance == 0x22);
	CHECK(package.Read(package.Entries()[0]) == std::vector<uint8_t> { 1, 2, 3, 4, 5 });
	const auto second = package.Read(package.Entries()[1]);
	CHECK(std::string(second.begin(), second.end()) == "abcdabcdabcdx");
}

TEST_CASE("a package with a shared type and group reads both entries") {
	const auto package = DbpfPackage::FromBytes(Package(TwoEntries(), 3));
	REQUIRE(package.Entries().size() == 2);
	CHECK(package.Entries()[1].type == 0x1bced3d7);
	CHECK(package.Entries()[1].group == 0);
	const auto second = package.Read(package.Entries()[1]);
	CHECK(second.size() == 13);
}

TEST_CASE("a truncated index throws") {
	auto bytes = Package(TwoEntries(), 0);
	bytes.resize(bytes.size() - 10);
	CHECK_THROWS_AS(DbpfPackage::FromBytes(bytes), DbpfError);
}

TEST_CASE("an index that claims more entries than it holds throws") {
	auto bytes = Package(TwoEntries(), 0);
	Put32(bytes, 0x24, 3);
	CHECK_THROWS_AS(DbpfPackage::FromBytes(bytes), DbpfError);
}

TEST_CASE("an entry past the end of the file throws") {
	auto bytes = Package(TwoEntries(), 0);
	const uint32_t indexOffset = bytes[0x40] | (bytes[0x41] << 8) | (bytes[0x42] << 16) | (bytes[0x43] << 24);
	// The first entry's offset (flags word, type, group, instance, then offset).
	Put32(bytes, indexOffset + 16, 0x7fff0000);
	CHECK_THROWS_AS(DbpfPackage::FromBytes(bytes), DbpfError);
}

TEST_CASE("a file that is not a package throws") {
	CHECK_THROWS_AS(DbpfPackage::FromBytes(std::vector<uint8_t>(0x80, 0)), DbpfError);
	CHECK_THROWS_AS(DbpfPackage::FromBytes(std::vector<uint8_t>(4, 0)), DbpfError);
}
