#ifndef _TESTS_NAVMESH_BUILDER_HEADER
#define _TESTS_NAVMESH_BUILDER_HEADER

// Synthetic .bfx meshes for the navmesh and navigation tests.

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace NavMeshBuilder {
	// Builds .bfx bytes for the tests, in the layout NavMesh reads (notes/client/navmesh.md of darkspin).
	struct TestPolygon {
		std::vector<glm::vec3> corners; // counter-clockwise from +z
		std::vector<int> neighbours; // per edge: the polygon over it, or -1
	};

	struct TestLayer {
		std::vector<TestPolygon> polygons;
		float radius = 1.f;
	};

	constexpr uint32_t headerSize = 0x13C;
	constexpr uint32_t prefixSize = 0x34;
	constexpr uint32_t edgeSize = 0x18;
	constexpr uint32_t treeSize = 0x40;

	inline void Put32(std::vector<uint8_t>& bytes, uint32_t value) {
		for (int shift = 0; shift < 32; shift += 8) {
			bytes.push_back(static_cast<uint8_t>(value >> shift));
		}
	}

	inline void PutFloat(std::vector<uint8_t>& bytes, float value) {
		uint32_t bits;
		std::memcpy(&bits, &value, sizeof(bits));
		Put32(bytes, bits);
	}

	inline void PutVec3(std::vector<uint8_t>& bytes, const glm::vec3& value) {
		PutFloat(bytes, value.x);
		PutFloat(bytes, value.y);
		PutFloat(bytes, value.z);
	}

	inline void Set32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
		for (int index = 0; index < 4; ++index) {
			bytes[offset + index] = static_cast<uint8_t>(value >> (8 * index));
		}
	}

	inline uint32_t Get32(const std::vector<uint8_t>& bytes, size_t offset) {
		uint32_t value = 0;
		for (int index = 0; index < 4; ++index) {
			value |= static_cast<uint32_t>(bytes[offset + index]) << (8 * index);
		}
		return value;
	}

	inline std::vector<uint8_t> BuildLayer(const TestLayer& layer, uint32_t index) {
		std::vector<uint32_t> offsets;
		uint32_t arena = 0;
		glm::vec3 low(1e30f), high(-1e30f);
		for (const TestPolygon& polygon : layer.polygons) {
			offsets.push_back(headerSize + arena);
			arena += prefixSize + edgeSize * static_cast<uint32_t>(polygon.corners.size());
			for (const glm::vec3& corner : polygon.corners) {
				low = glm::min(low, corner);
				high = glm::max(high, corner);
			}
		}

		std::vector<uint8_t> bytes;
		Put32(bytes, 0x1C);
		Put32(bytes, index);
		Put32(bytes, arena);
		Put32(bytes, headerSize + arena + 0x1C + treeSize);
		PutFloat(bytes, 1.f); // build scale
		PutFloat(bytes, 0.15f); // quantum
		PutFloat(bytes, layer.radius);
		PutFloat(bytes, 0.5f); // step
		PutFloat(bytes, 2.f); // height
		PutVec3(bytes, low);
		PutVec3(bytes, high);
		bytes.resize(headerSize, 0);

		for (const TestPolygon& polygon : layer.polygons) {
			glm::vec3 center(0);
			for (const glm::vec3& corner : polygon.corners) {
				center += corner;
			}
			center /= static_cast<float>(polygon.corners.size());
			float radius = 0;
			for (const glm::vec3& corner : polygon.corners) {
				radius = std::max(radius, glm::distance(corner, center));
			}

			bytes.resize(bytes.size() + 0x10, 0);
			PutVec3(bytes, center);
			PutFloat(bytes, radius);
			Put32(bytes, 0); // user data
			Put32(bytes, 0);
			Put32(bytes, static_cast<uint32_t>(polygon.corners.size()) | 0xFFFFu << 7 | index << 23);
			Put32(bytes, 0x2110000);
			Put32(bytes, 0);
			for (size_t edge = 0; edge < polygon.corners.size(); ++edge) {
				const int neighbour = polygon.neighbours[edge];
				Put32(bytes, neighbour < 0 ? 0 : offsets[neighbour]);
				PutVec3(bytes, polygon.corners[edge]);
				Put32(bytes, 0xFFFF0000u);
				Put32(bytes, neighbour < 0 ? 0 : 1000);
			}
		}

		PutVec3(bytes, low);
		PutVec3(bytes, high);
		Put32(bytes, treeSize);
		bytes.resize(bytes.size() + treeSize, 0);
		return bytes;
	}

	inline std::vector<uint8_t> BuildMesh(const std::vector<TestLayer>& layers) {
		std::vector<uint8_t> body;
		for (uint32_t index = 0; index < layers.size(); ++index) {
			const auto layer = BuildLayer(layers[index], index);
			body.insert(body.end(), layer.begin(), layer.end());
		}

		std::vector<uint8_t> bytes;
		Put32(bytes, 0);
		Put32(bytes, 2);
		Put32(bytes, static_cast<uint32_t>(body.size() + 0x18));
		Put32(bytes, 0);
		Put32(bytes, 0);
		Put32(bytes, 0);
		Put32(bytes, 0x10000);
		Put32(bytes, static_cast<uint32_t>(body.size() + 0xC));
		Put32(bytes, 0);
		Put32(bytes, 0);
		Put32(bytes, 0x1C);
		Put32(bytes, static_cast<uint32_t>(layers.size()));
		bytes.insert(bytes.end(), body.begin(), body.end());
		return bytes;
	}

	// A field of rectangular cells between the lines xs and ys; cell (x, y) is polygon number
	// y * (xs.size() - 1) + x counted without the holes. The height of the ground is slope * x.
	inline TestLayer Field(const std::vector<float>& xs, const std::vector<float>& ys, const std::set<std::pair<int, int>>& holes = {},
		float slope = 0, float radius = 1.f) {
		const int width = static_cast<int>(xs.size()) - 1;
		const int height = static_cast<int>(ys.size()) - 1;
		std::map<std::pair<int, int>, int> index;
		TestLayer layer;
		layer.radius = radius;
		for (int y = 0; y < height; ++y) {
			for (int x = 0; x < width; ++x) {
				if (!holes.count({ x, y })) {
					index[{ x, y }] = static_cast<int>(layer.polygons.size());
					layer.polygons.emplace_back();
				}
			}
		}
		for (const auto& [at, polygon] : index) {
			const auto [x, y] = at;
			const float x0 = xs[x], x1 = xs[x + 1], y0 = ys[y], y1 = ys[y + 1];
			TestPolygon& made = layer.polygons[polygon];
			made.corners = { { x0, y0, slope * x0 }, { x1, y0, slope * x1 }, { x1, y1, slope * x1 }, { x0, y1, slope * x0 } };
			const std::pair<int, int> around[4] = { { x, y - 1 }, { x + 1, y }, { x, y + 1 }, { x - 1, y } };
			for (const auto& next : around) {
				const auto found = index.find(next);
				made.neighbours.push_back(found == index.end() ? -1 : found->second);
			}
		}
		return layer;
	}

	// A width x height field of square cells.
	inline TestLayer Grid(int width, int height, const std::set<std::pair<int, int>>& holes = {}, float cell = 2.f,
		glm::vec2 origin = { 0, 0 }, float slope = 0, float radius = 1.f) {
		std::vector<float> xs, ys;
		for (int x = 0; x <= width; ++x) {
			xs.push_back(origin.x + x * cell);
		}
		for (int y = 0; y <= height; ++y) {
			ys.push_back(origin.y + y * cell);
		}
		return Field(xs, ys, holes, slope, radius);
	}
}

#endif
