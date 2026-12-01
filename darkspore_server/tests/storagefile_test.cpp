
// Include
#include "sporenet/storagefile.h"

#include <doctest/doctest.h>
#include <pugixml.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

using namespace SporeNet;
namespace fs = std::filesystem;

namespace {
	// A fresh folder under the system temp folder, removed at the end.
	struct TempFolder {
		fs::path path;
		TempFolder() {
			std::random_device device;
			path = fs::temp_directory_path() / ("phylum-storage-test-" + std::to_string(device()));
			fs::create_directories(path);
		}
		~TempFolder() {
			std::error_code error;
			StorageFile::SetCheckMode(false);
			fs::remove_all(path, error);
		}
	};

	pugi::xml_document Document(const char* value) {
		pugi::xml_document document;
		document.append_child("user").append_child("name").text().set(value);
		return document;
	}

	std::string Read(const fs::path& path) {
		std::ifstream file(path, std::ios::binary);
		std::stringstream text;
		text << file.rdbuf();
		return text.str();
	}
}

TEST_CASE("a save is atomic and keeps one .bak of the old file per run") {
	TempFolder folder;
	StorageFile::SetCheckMode(false);
	StorageFile::ResetRunForTest();
	const auto file = folder.path / "user.xml";
	REQUIRE(StorageFile::Save(Document("first"), file));
	CHECK_FALSE(fs::exists(folder.path / "user.xml.tmp"));
	CHECK_FALSE(fs::exists(folder.path / "user.xml.bak")); // nothing to back up yet
	CHECK(Read(file).find("first") != std::string::npos);

	StorageFile::ResetRunForTest(); // a new server run
	REQUIRE(StorageFile::Save(Document("second"), file));
	CHECK(Read(folder.path / "user.xml.bak").find("first") != std::string::npos);
	REQUIRE(StorageFile::Save(Document("third"), file));
	// Still the file from before this run.
	CHECK(Read(folder.path / "user.xml.bak").find("first") != std::string::npos);
	CHECK(Read(file).find("third") != std::string::npos);
}

TEST_CASE("the first backup with a tag is never overwritten") {
	TempFolder folder;
	StorageFile::SetCheckMode(false);
	const auto file = folder.path / "user.xml";
	REQUIRE(StorageFile::Save(Document("original"), file));
	REQUIRE(StorageFile::SaveFirstBackup(file, "pre-loot"));
	const auto copy = Read(folder.path / "user.xml.pre-loot");
	CHECK(copy == Read(file));
	REQUIRE(StorageFile::Save(Document("changed"), file));
	REQUIRE(StorageFile::SaveFirstBackup(file, "pre-loot"));
	CHECK(Read(folder.path / "user.xml.pre-loot") == copy);
	CHECK(copy.find("original") != std::string::npos);
}

TEST_CASE("check mode saves only under storage/check and never into the install through the data link") {
	TempFolder folder;
	// An install with a Server folder and its data, and a srv folder whose data links there.
	const auto server = folder.path / "install" / "Server";
	fs::create_directories(server / "data");
	fs::create_directories(server / "storage" / "user");
	const auto srv = folder.path / "srv";
	fs::create_directories(srv);
	fs::create_directory_symlink(server / "data", srv / "data");

	StorageFile::SetCheckMode(true, srv);
	CHECK(fs::is_directory(srv / "storage" / "check"));
	CHECK_FALSE(StorageFile::Refusal(srv / "storage" / "check" / "modifier-check.xml"));
	CHECK(StorageFile::Save(Document("check"), srv / "storage" / "check" / "modifier-check.xml"));
	CHECK(StorageFile::Refusal(srv / "storage" / "user" / "a@a.xml"));
	CHECK(StorageFile::Refusal(srv / "data" / "x.xml"));
	CHECK(StorageFile::Refusal(srv / "data" / ".." / "storage" / "user" / "a@a.xml"));
	CHECK(StorageFile::Refusal(server / "storage" / "user" / "a@a.xml"));
	CHECK_FALSE(StorageFile::Save(Document("no"), server / "storage" / "user" / "a@a.xml"));
	CHECK_FALSE(fs::exists(server / "storage" / "user" / "a@a.xml"));
	CHECK_FALSE(StorageFile::SaveFirstBackup(srv / "data" / ".." / "x.xml", "pre-loot"));

	// Run from the install's Server folder itself, a check saves nothing and makes no folder.
	StorageFile::SetCheckMode(true, server);
	CHECK_FALSE(fs::exists(server / "storage" / "check"));
	CHECK(StorageFile::Refusal(server / "storage" / "check" / "modifier-check.xml"));
	StorageFile::SetCheckMode(false);
	CHECK_FALSE(StorageFile::Refusal(server / "storage" / "user" / "a@a.xml"));
}
