
// Include
#include "http/requestlog.h"

#include <doctest/doctest.h>

#include <string>

TEST_CASE("a failed request is always a line with its note") {
	HTTP::RequestLog log;
	for (int i = 0; i < 2; ++i) {
		const auto line = log.Record("GET", "/template_png/missing.png", 404, "no file data/www/static/template_png/missing.png");
		REQUIRE(line);
		CHECK(*line == "[HTTP] 404 GET /template_png/missing.png: no file data/www/static/template_png/missing.png");
	}
	const auto bare = log.Record("GET", "/nothing", 404, "");
	REQUIRE(bare);
	CHECK(*bare == "[HTTP] 404 GET /nothing");
}

TEST_CASE("successes are counted by kind and printed at 1, 10, 100") {
	HTTP::RequestLog log;
	int lines = 0;
	for (int i = 1; i <= 100; ++i) {
		const auto line = log.Record("GET", "/template_png/" + std::to_string(i) + ".png", 200, "");
		if (i == 1 || i == 10 || i == 100) {
			REQUIRE(line);
			CHECK(*line == "[HTTP] template_png: " + std::to_string(i) + " served");
			++lines;
		} else {
			CHECK_FALSE(line);
		}
	}
	CHECK(lines == 3);
	// Another kind has its own count.
	CHECK(log.Record("GET", "/creature_png/1.png", 200, ""));
}

TEST_CASE("a fallback image is a line though it succeeded") {
	HTTP::RequestLog log;
	const auto line = log.Record("GET", "/creature_png/x.png", 200, "no file, sent default.png");
	REQUIRE(line);
	CHECK(*line == "[HTTP] 200 GET /creature_png/x.png: no file, sent default.png");
}

TEST_CASE("an api call's kind names its method") {
	CHECK(HTTP::RequestLog::KindOf("/recap/api?method=api.game.registration&name=a") == "recap/api api.game.registration");
	CHECK(HTTP::RequestLog::KindOf("/template_png/x.png") == "template_png");
	CHECK(HTTP::RequestLog::KindOf("/") == "/");
}

TEST_CASE("a failed registration's line has no password in it") {
	// The Register page sends name, email and pass in the query. A retry after the dialog hangs fails
	// with a 500, because the first try saved the account.
	HTTP::RequestLog log;
	const auto line = log.Record("GET", "/recap/api?name=a&email=a%40a&pass=hunter2&avatar=1&method=api.game.registration",
		500, "");
	REQUIRE(line);
	CHECK(*line == "[HTTP] 500 GET /recap/api api.game.registration");
	CHECK(line->find("hunter2") == std::string::npos);
	CHECK(line->find("a%40a") == std::string::npos);

	// A query with no method is left out whole.
	const auto other = log.Record("GET", "/template_png/x.png?pass=hunter2", 404, "no file");
	REQUIRE(other);
	CHECK(*other == "[HTTP] 404 GET /template_png/x.png: no file");
}
