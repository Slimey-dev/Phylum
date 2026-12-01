
#ifndef _SPORENET_STORAGEFILE_HEADER
#define _SPORENET_STORAGEFILE_HEADER

// Include
#include <filesystem>
#include <optional>
#include <string>

namespace pugi {
	class xml_document;
}

// SporeNet
namespace SporeNet {
	// StorageFile
	// How account files are written (docs/loot.md):
	// - atomically: the document goes to <file>.tmp, which is flushed to the disk (fsync, not on Windows) and
	//   then renamed over the file, and the folder is flushed after the rename; the .bak and the tagged
	//   copy below are flushed too;
	// - the first save of a file in a server run first copies the old file to <file>.bak (once per run);
	// - SaveFirstBackup(file, tag) copies the file to <file>.<tag> only if that does not exist yet, so the
	//   first such copy is never overwritten (the loot track's "pre-loot" copy); a copy this call made but
	//   could not flush is removed again, so the next call makes it afresh.
	// In --check-scripts (check mode) a save may only go under <root>/storage/check, never under the
	// data folder or the folder above it (the install's Server folder, through the data link); the
	// folder is created when it is allowed. Run from the install's Server folder, a check saves nothing.
	class StorageFile {
		public:
			static void SetCheckMode(bool on, std::filesystem::path root = std::filesystem::current_path());
			static bool CheckMode();
			// <root>/storage/check
			static std::filesystem::path CheckFolder();

			// Why a save to this path is refused, or nothing when it is allowed.
			static std::optional<std::string> Refusal(const std::filesystem::path& path);

			static bool Save(const pugi::xml_document& document, const std::filesystem::path& path, std::string* error = nullptr);
			static bool SaveFirstBackup(const std::filesystem::path& path, const std::string& tag, std::string* error = nullptr);

			// Tests: forget which files were backed up in this "run".
			static void ResetRunForTest();
	};
}

#endif
