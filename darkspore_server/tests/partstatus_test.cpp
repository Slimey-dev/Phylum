
// Include
#include "sporenet/part.h"

#include <doctest/doctest.h>

using namespace SporeNet;

TEST_CASE("updatePartStatus ids are getPartList's 1-based positions") {
	Parts parts;
	parts.AddPart(Part(2));
	parts.AddPart(Part(3));
	CHECK(parts.SetStatuses({ 1 }, { 7 }) == 1);
	CHECK(parts.GetPart(0).GetStatus() == 7);
	CHECK(parts.GetPart(1).GetStatus() == 0);
	CHECK(parts.SetStatuses({ 2 }, { 9 }) == 1);
	CHECK(parts.GetPart(1).GetStatus() == 9);
}

TEST_CASE("updatePartStatus skips id 0 and ids past the end") {
	Parts parts;
	parts.AddPart(Part(2));
	parts.AddPart(Part(3));
	CHECK(parts.SetStatuses({ 0, 3, 1000 }, { 1, 2, 3 }) == 0);
	CHECK(parts.GetPart(0).GetStatus() == 0);
	CHECK(parts.GetPart(1).GetStatus() == 0);
	// More ids than statuses: only the pairs.
	CHECK(parts.SetStatuses({ 1, 2 }, { 4 }) == 1);
}
