#include <doctest/doctest.h>

#include "raknet/sendreceipts.h"

#include <string>

using RakNet::SendReceipts;

TEST_CASE("receipts are counted by the packet they were for") {
	SendReceipts receipts;
	receipts.Sent(1, 0x91, 1000);
	receipts.Sent(2, 0x91, 1000);
	receipts.Sent(3, 0x95, 1000);
	CHECK(receipts.Acked(1) == 0x91);
	CHECK(receipts.Lost(2) == 0x91);
	CHECK(receipts.Lost(3) == 0x95);
	// Each receipt is answered once; an unknown one counts as nothing.
	CHECK_FALSE(receipts.Acked(1).has_value());
	CHECK_FALSE(receipts.Lost(9).has_value());
	CHECK(receipts.GetCounts().at(0x91).acked == 1);
	CHECK(receipts.GetCounts().at(0x91).lost == 1);
	CHECK(receipts.GetCounts().at(0x95).lost == 1);
}

TEST_CASE("a report goes once a minute with the counts since the last one") {
	SendReceipts receipts;
	auto name = [](uint8_t id) { return id == 0x91 ? std::string("ObjectPlayerMove") : std::to_string(id); };
	CHECK_FALSE(receipts.Report(1000, name).has_value());
	receipts.Sent(1, 0x91, 1000);
	receipts.Lost(1);
	CHECK_FALSE(receipts.Report(30000, name).has_value());
	const auto line = receipts.Report(61000, name);
	REQUIRE(line.has_value());
	CHECK(*line == "[NET] receipts lost/acked: ObjectPlayerMove=1/0");
	CHECK(receipts.GetCounts().empty());
	CHECK_FALSE(receipts.Report(130000, name).has_value());
}

TEST_CASE("a receipt never answered is forgotten") {
	SendReceipts receipts;
	receipts.Sent(1, 0x91, 0);
	receipts.Sent(2, 0x91, SendReceipts::forgetMs + 10);
	CHECK_FALSE(receipts.Lost(1).has_value());
	CHECK(receipts.Lost(2) == 0x91);
}
