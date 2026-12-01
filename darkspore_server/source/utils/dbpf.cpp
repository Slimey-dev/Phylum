
// Include
#include "dbpf.h"

#include <format>
#include <fstream>
#include <iterator>

// utils
namespace utils {
	namespace {
		uint32_t U32(const std::vector<uint8_t>& bytes, size_t offset) {
			if (offset > bytes.size() || bytes.size() - offset < 4) {
				throw DbpfError(std::format("read of 4 bytes at {:#x} past the end ({:#x})", offset, bytes.size()));
			}
			return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
				(static_cast<uint32_t>(bytes[offset + 2]) << 16) | (static_cast<uint32_t>(bytes[offset + 3]) << 24);
		}

		uint16_t U16(const std::vector<uint8_t>& bytes, size_t offset) {
			if (offset > bytes.size() || bytes.size() - offset < 2) {
				throw DbpfError(std::format("read of 2 bytes at {:#x} past the end ({:#x})", offset, bytes.size()));
			}
			return static_cast<uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
		}
	}

	DbpfPackage DbpfPackage::Open(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file) {
			throw DbpfError("cannot open " + path.string());
		}
		std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		return FromBytes(std::move(bytes));
	}

	DbpfPackage DbpfPackage::FromBytes(std::vector<uint8_t> bytes) {
		DbpfPackage package;
		package.mBytes = std::move(bytes);
		package.ParseIndex();
		return package;
	}

	// The header: "DBPF", major 3 at +4; the index's entry count at +0x24, its size at +0x2c and its
	// offset at +0x40. The index starts with a flags word: bit 0 = one type for all entries, bit 1 = one
	// group, bit 2 = one shared extra word (skipped), each followed by its value. Then per entry: the
	// type and group unless shared, the instance, the offset, the compressed size (bit 31 set), the
	// size, the compression (0xffff RefPack) and a 2-byte committed flag.
	void DbpfPackage::ParseIndex() {
		if (mBytes.size() < 0x60) {
			throw DbpfError(std::format("file too short for a header ({} bytes)", mBytes.size()));
		}
		if (mBytes[0] != 'D' || mBytes[1] != 'B' || mBytes[2] != 'P' || mBytes[3] != 'F') {
			throw DbpfError("not a DBPF file");
		}
		const uint32_t count = U32(mBytes, 0x24);
		const uint32_t indexSize = U32(mBytes, 0x2c);
		const uint32_t indexOffset = U32(mBytes, 0x40);
		if (indexOffset > mBytes.size() || mBytes.size() - indexOffset < indexSize) {
			throw DbpfError(std::format("index at {:#x}+{:#x} past the end ({:#x})", indexOffset, indexSize, mBytes.size()));
		}
		const size_t indexEnd = static_cast<size_t>(indexOffset) + indexSize;
		size_t p = indexOffset;
		const auto next = [this, &p, indexEnd]() {
			if (p + 4 > indexEnd) {
				throw DbpfError(std::format("index entry at {:#x} past the index end {:#x}", p, indexEnd));
			}
			const auto value = U32(mBytes, p);
			p += 4;
			return value;
		};
		const uint32_t flags = next();
		const bool sharedType = flags & 1;
		const bool sharedGroup = flags & 2;
		const uint32_t type = sharedType ? next() : 0;
		const uint32_t group = sharedGroup ? next() : 0;
		if (flags & 4) {
			(void)next();
		}

		mEntries.clear();
		mEntries.reserve(count);
		for (uint32_t i = 0; i < count; ++i) {
			DbpfEntry entry;
			entry.type = sharedType ? type : next();
			entry.group = sharedGroup ? group : next();
			entry.instance = next();
			entry.offset = next();
			entry.compressedSize = next() & 0x7fffffff;
			entry.size = next();
			const uint32_t compression = next();
			entry.compression = static_cast<uint16_t>(compression & 0xffff);
			if (entry.offset > mBytes.size() || mBytes.size() - entry.offset < entry.compressedSize) {
				throw DbpfError(std::format("entry {:08x}!{:08x} at {:#x}+{:#x} past the end ({:#x})", entry.type,
					entry.instance, entry.offset, entry.compressedSize, mBytes.size()));
			}
			mEntries.push_back(entry);
		}
	}

	std::vector<uint8_t> DbpfPackage::Read(const DbpfEntry& entry) const {
		if (entry.offset > mBytes.size() || mBytes.size() - entry.offset < entry.compressedSize) {
			throw DbpfError(std::format("entry at {:#x}+{:#x} past the end ({:#x})", entry.offset, entry.compressedSize, mBytes.size()));
		}
		const uint8_t* data = mBytes.data() + entry.offset;
		if (entry.compression == 0xffff) {
			auto out = RefPackDecompress(data, entry.compressedSize);
			if (out.size() != entry.size) {
				throw DbpfError(std::format("entry {:08x}!{:08x} decompressed to {} bytes, the index says {}", entry.type,
					entry.instance, out.size(), entry.size));
			}
			return out;
		}
		return std::vector<uint8_t>(data, data + entry.compressedSize);
	}

	// RefPack: a 2-byte header (flags, 0xfb) and the output size (3 bytes, or 4 with flag 0x80), big
	// endian; then commands, each copying some literal bytes from the input and some bytes from earlier
	// output. 0xfc..0xff ends the stream with up to 3 literal bytes.
	std::vector<uint8_t> RefPackDecompress(const uint8_t* src, size_t size) {
		if (size < 5) {
			throw DbpfError("RefPack stream too short");
		}
		size_t p = 0;
		const uint8_t flags = src[0];
		p = 2;
		size_t outSize = 0;
		if (flags & 0x80) {
			if (size < 6) {
				throw DbpfError("RefPack stream too short");
			}
			outSize = (static_cast<size_t>(src[2]) << 24) | (static_cast<size_t>(src[3]) << 16) | (static_cast<size_t>(src[4]) << 8) | src[5];
			p = 6;
		} else {
			outSize = (static_cast<size_t>(src[2]) << 16) | (static_cast<size_t>(src[3]) << 8) | src[4];
			p = 5;
		}
		// Every output byte needs at least one input bit or more; a header claiming far more than any
		// stream could give is rejected before the allocation.
		if (outSize > size * 1024 + 1024) {
			throw DbpfError(std::format("RefPack output size {} too large for a {}-byte stream", outSize, size));
		}

		std::vector<uint8_t> out;
		out.reserve(outSize);
		const auto need = [size, &p](size_t n) {
			if (p + n > size) {
				throw DbpfError(std::format("RefPack read of {} bytes at {} past the stream end {}", n, p, size));
			}
		};
		const auto literal = [&](size_t n) {
			need(n);
			if (out.size() + n > outSize) {
				throw DbpfError("RefPack literal past the output size");
			}
			out.insert(out.end(), src + p, src + p + n);
			p += n;
		};
		const auto copy = [&](size_t n, size_t offset) {
			if (offset == 0 || offset > out.size()) {
				throw DbpfError(std::format("RefPack copy from {} back with only {} bytes out", offset, out.size()));
			}
			if (out.size() + n > outSize) {
				throw DbpfError("RefPack copy past the output size");
			}
			for (size_t i = 0; i < n; ++i) {
				out.push_back(out[out.size() - offset]);
			}
		};

		while (p < size) {
			const uint8_t b0 = src[p];
			size_t plain = 0;
			size_t num = 0;
			size_t offset = 0;
			if (b0 < 0x80) {
				need(2);
				const uint8_t b1 = src[p + 1];
				p += 2;
				plain = b0 & 3;
				num = ((b0 & 0x1c) >> 2) + 3;
				offset = ((b0 & 0x60) << 3) + b1 + 1;
			} else if (b0 < 0xc0) {
				need(3);
				const uint8_t b1 = src[p + 1];
				const uint8_t b2 = src[p + 2];
				p += 3;
				plain = (b1 >> 6) & 3;
				num = (b0 & 0x3f) + 4;
				offset = ((b1 & 0x3f) << 8) + b2 + 1;
			} else if (b0 < 0xe0) {
				need(4);
				const uint8_t b1 = src[p + 1];
				const uint8_t b2 = src[p + 2];
				const uint8_t b3 = src[p + 3];
				p += 4;
				plain = b0 & 3;
				num = ((b0 & 0x0c) << 6) + b3 + 5;
				offset = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1;
			} else if (b0 < 0xfc) {
				p += 1;
				plain = ((b0 & 0x1f) << 2) + 4;
			} else {
				p += 1;
				literal(b0 & 3);
				break;
			}
			literal(plain);
			if (num) {
				copy(num, offset);
			}
		}
		if (out.size() != outSize) {
			throw DbpfError(std::format("RefPack stream gave {} bytes, its header says {}", out.size(), outSize));
		}
		return out;
	}
}
