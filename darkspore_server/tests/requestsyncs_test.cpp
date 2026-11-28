#include <doctest/doctest.h>

#include "game/requestsyncs.h"

using Game::RequestSyncs;

TEST_CASE("an accepted sync is known for 3 s, a pursued one for the chase's 8 s") {
	RequestSyncs syncs;
	syncs.Record(151, RequestSyncs::Answer::Pursued, 1000);
	CHECK(syncs.Was(151, RequestSyncs::Answer::Pursued, 1000));
	CHECK_FALSE(syncs.Was(151, RequestSyncs::Answer::Accepted, 1000));
	CHECK(syncs.Was(151, RequestSyncs::Answer::Pursued, 9000));
	CHECK_FALSE(syncs.Was(151, RequestSyncs::Answer::Pursued, 9001));

	syncs.Record(151, RequestSyncs::Answer::Accepted, 1200);
	CHECK(syncs.Was(151, RequestSyncs::Answer::Accepted, 4200));
	CHECK_FALSE(syncs.Was(151, RequestSyncs::Answer::Accepted, 4201));
	CHECK_FALSE(syncs.Was(152, RequestSyncs::Answer::Accepted, 1200));
	// Nothing recorded at time 0 counts as seen.
	CHECK_FALSE(syncs.Was(0, RequestSyncs::Answer::Accepted, 0));
}

TEST_CASE("the retry shape is target 0 with the flag byte 1, whatever the bytes above it") {
	CHECK(RequestSyncs::IsRetryShape(0, 0xFFFFFF01u));
	CHECK(RequestSyncs::IsRetryShape(0, 0x7BEE1E01u));
	CHECK_FALSE(RequestSyncs::IsRetryShape(0, 0x7BEE1E00u));
	CHECK_FALSE(RequestSyncs::IsRetryShape(341, 0xFFFFFF01u));
}
