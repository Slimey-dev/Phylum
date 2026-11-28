#include <doctest/doctest.h>

#include "raknet/netreport.h"

#include <string>

using RakNet::LinkSample;
using RakNet::NetReport;

TEST_CASE("a NET report goes at connect and then once a minute, with nothing ever coming back") {
	NetReport report;
	CHECK(report.Due(1, 1000));
	report.CountSent(1, false, 40);
	const auto first = report.Report(1, 1000, LinkSample {});
	CHECK(first.starts_with("[NET] client=1 "));

	CHECK_FALSE(report.Due(1, 1000 + 30000));
	CHECK_FALSE(report.Due(1, 1000 + NetReport::reportMs - 1));
	CHECK(report.Due(1, 1000 + NetReport::reportMs));
	CHECK(report.Report(1, 1000 + NetReport::reportMs, std::nullopt).find("stats=none") != std::string::npos);
	CHECK_FALSE(report.Due(1, 1000 + NetReport::reportMs + 1));
}

TEST_CASE("the report gives each minute's resends against the reliable bytes sent in it") {
	NetReport report;
	LinkSample sample;
	sample.bytesResent = 500;
	report.Report(2, 0, sample);

	report.CountSent(2, true, 600);
	report.CountSent(2, true, 400);
	report.CountSent(2, false, 9000);
	sample.bytesResent = 550;
	sample.bytesSent = 10000;
	sample.pingMs = 12;
	const auto line = report.Report(2, NetReport::reportMs, sample);
	CHECK(line.find("s=60") != std::string::npos);
	CHECK(line.find("messages reliable/unreliable=2/1") != std::string::npos);
	CHECK(line.find("reliableBytes=1000") != std::string::npos);
	CHECK(line.find("resentBytes=50") != std::string::npos);
	CHECK(line.find("resent=5.0%") != std::string::npos);
	CHECK(line.find("resentOfAll=0.5%") != std::string::npos);
	CHECK(line.find("sentBytes=10000") != std::string::npos);
	CHECK(line.find("ping=12ms") != std::string::npos);
}

TEST_CASE("a client that left starts over") {
	NetReport report;
	report.Report(3, 0, std::nullopt);
	CHECK_FALSE(report.Due(3, 10));
	report.Forget(3);
	CHECK(report.Due(3, 10));
}
