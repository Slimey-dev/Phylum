
// Include
#include "storagefile.h"

#include <pugixml.hpp>

#include <mutex>
#include <set>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

// SporeNet
namespace SporeNet {
	namespace {
		std::mutex gMutex;
		bool gCheckMode = false;
		std::filesystem::path gRoot;
		std::set<std::string> gBackedUp;

		std::filesystem::path Canonical(const std::filesystem::path& path) {
			std::error_code error;
			auto canonical = std::filesystem::weakly_canonical(std::filesystem::absolute(path, error), error);
			return error ? std::filesystem::absolute(path).lexically_normal() : canonical;
		}

		// Whether `path` is `folder` or lies inside it (both canonical).
		bool Inside(const std::filesystem::path& path, const std::filesystem::path& folder) {
			auto p = path.begin();
			for (auto f = folder.begin(); f != folder.end(); ++f, ++p) {
				if (f->empty()) {
					continue;
				}
				if (p == path.end() || *p != *f) {
					return false;
				}
			}
			return true;
		}

		// Puts a written file's bytes on the disk (fsync) before anything relies on them, so a power cut
		// right after a save cannot leave the account renamed over an empty or partial file. Windows:
		// nothing (as before).
		bool FlushFile(const std::filesystem::path& path) {
#ifndef _WIN32
			const int fd = ::open(path.c_str(), O_RDONLY);
			if (fd < 0) {
				return false;
			}
			const bool flushed = ::fsync(fd) == 0;
			::close(fd);
			return flushed;
#else
			return true;
#endif
		}

		// Puts a rename in the folder on the disk. Best effort: the rename itself already took.
		void FlushFolder(const std::filesystem::path& folder) {
#ifndef _WIN32
			const int fd = ::open(folder.empty() ? "." : folder.c_str(), O_RDONLY | O_DIRECTORY);
			if (fd >= 0) {
				::fsync(fd);
				::close(fd);
			}
#endif
		}

		std::optional<std::string> RefusalLocked(const std::filesystem::path& path) {
			if (!gCheckMode) {
				return std::nullopt;
			}
			const auto target = Canonical(path);
			const auto checkFolder = Canonical(gRoot / "storage" / "check");
			std::error_code error;
			for (const auto& guarded : { gRoot / "data", gRoot / "data" / ".." }) {
				if (!std::filesystem::exists(gRoot / "data", error)) {
					break;
				}
				const auto folder = Canonical(guarded);
				if (Inside(checkFolder, folder) || Inside(target, folder)) {
					return "check mode: " + target.string() + " is under " + folder.string();
				}
			}
			if (!Inside(target, checkFolder)) {
				return "check mode: " + target.string() + " is outside " + checkFolder.string();
			}
			return std::nullopt;
		}
	}

	void StorageFile::SetCheckMode(bool on, std::filesystem::path root) {
		std::lock_guard lock(gMutex);
		gCheckMode = on;
		gRoot = std::move(root);
		if (on && !RefusalLocked(gRoot / "storage" / "check" / "probe")) {
			std::error_code error;
			std::filesystem::create_directories(gRoot / "storage" / "check", error);
		}
	}

	bool StorageFile::CheckMode() {
		std::lock_guard lock(gMutex);
		return gCheckMode;
	}

	std::filesystem::path StorageFile::CheckFolder() {
		std::lock_guard lock(gMutex);
		return gRoot / "storage" / "check";
	}

	std::optional<std::string> StorageFile::Refusal(const std::filesystem::path& path) {
		std::lock_guard lock(gMutex);
		return RefusalLocked(path);
	}

	bool StorageFile::Save(const pugi::xml_document& document, const std::filesystem::path& path, std::string* error) {
		std::lock_guard lock(gMutex);
		if (const auto refusal = RefusalLocked(path)) {
			if (error) *error = *refusal;
			return false;
		}
		std::error_code fsError;
		const auto key = Canonical(path).string();
		if (!gBackedUp.contains(key) && std::filesystem::exists(path, fsError)) {
			auto backup = path;
			backup += ".bak";
			std::filesystem::copy_file(path, backup, std::filesystem::copy_options::overwrite_existing, fsError);
			if (fsError || !FlushFile(backup)) {
				if (error) *error = "cannot write " + backup.string() + (fsError ? ": " + fsError.message() : ": not flushed");
				return false;
			}
		}
		gBackedUp.insert(key);

		auto temporary = path;
		temporary += ".tmp";
		if (!document.save_file(temporary.c_str(), "\t", 1U, pugi::encoding_latin1) || !FlushFile(temporary)) {
			if (error) *error = "cannot write " + temporary.string();
			return false;
		}
		std::filesystem::rename(temporary, path, fsError);
		if (fsError) {
			if (error) *error = "cannot rename " + temporary.string() + ": " + fsError.message();
			return false;
		}
		FlushFolder(path.parent_path());
		return true;
	}

	bool StorageFile::SaveFirstBackup(const std::filesystem::path& path, const std::string& tag, std::string* error) {
		std::lock_guard lock(gMutex);
		auto backup = path;
		backup += "." + tag;
		if (const auto refusal = RefusalLocked(backup)) {
			if (error) *error = *refusal;
			return false;
		}
		std::error_code fsError;
		if (std::filesystem::exists(backup, fsError) || !std::filesystem::exists(path, fsError)) {
			return true;
		}
		std::filesystem::copy_file(path, backup, std::filesystem::copy_options::none, fsError);
		if (fsError || !FlushFile(backup)) {
			if (error) *error = "cannot write " + backup.string() + (fsError ? ": " + fsError.message() : ": not flushed");
			// The copy this call made but could not put on the disk (or a partial one) goes, so the next
			// commit makes it again from the still reward-free file instead of taking it as made. Never a
			// copy that was there already.
			if (fsError != std::errc::file_exists) {
				std::error_code ignored;
				std::filesystem::remove(backup, ignored);
			}
			return false;
		}
		FlushFolder(path.parent_path());
		return true;
	}

	void StorageFile::ResetRunForTest() {
		std::lock_guard lock(gMutex);
		gBackedUp.clear();
	}
}
