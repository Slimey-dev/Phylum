
// Include
#include "requestlog.h"

#include <algorithm>

// HTTP
namespace HTTP {
	namespace {
		bool IsPowerOfTen(uint64_t count) {
			while (count >= 10 && count % 10 == 0) {
				count /= 10;
			}
			return count == 1;
		}
	}

	// RequestLog
	std::optional<std::string> RequestLog::Record(std::string_view method, std::string_view target, unsigned status,
		std::string_view note) {
		if (status >= 400 || !note.empty()) {
			const std::string request = std::to_string(status) + " " + std::string(method) + " " + Describe(target);
			return "[HTTP] " + request + (note.empty() ? "" : ": " + std::string(note));
		}

		const auto kind = KindOf(target);
		uint64_t count;
		{
			std::lock_guard lock(mMutex);
			count = ++mServed[kind];
		}
		if (IsPowerOfTen(count)) {
			return "[HTTP] " + kind + ": " + std::to_string(count) + " served";
		}
		return std::nullopt;
	}

	std::string RequestLog::Describe(std::string_view target) {
		const auto queryStart = target.find('?');
		std::string result(target.substr(0, queryStart));
		if (queryStart != std::string_view::npos) {
			if (const auto apiMethod = MethodOf(target.substr(queryStart + 1)); !apiMethod.empty()) {
				result += " " + std::string(apiMethod);
			}
		}
		return result;
	}

	std::string_view RequestLog::MethodOf(std::string_view query) {
		for (size_t start = 0; start < query.size();) {
			const auto end = std::min(query.find('&', start), query.size());
			const auto pair = query.substr(start, end - start);
			if (pair.starts_with("method=")) {
				return pair.substr(7);
			}
			start = end + 1;
		}
		return {};
	}

	std::string RequestLog::KindOf(std::string_view target) {
		const auto queryStart = target.find('?');
		const auto path = target.substr(0, queryStart);
		const auto query = queryStart == std::string_view::npos ? std::string_view() : target.substr(queryStart + 1);

		auto kind = path.substr(path.starts_with('/') ? 1 : 0);
		if (const auto slash = kind.find('/'); slash != std::string_view::npos) {
			// The api is one path, so its method tells its calls apart.
			if (kind.substr(slash + 1).find('/') == std::string_view::npos && kind.ends_with("/api")) {
				// keep "recap/api"
			} else {
				kind = kind.substr(0, slash);
			}
		}

		std::string result(kind.empty() ? "/" : kind);
		if (const auto apiMethod = MethodOf(query); !apiMethod.empty()) {
			result += " " + std::string(apiMethod);
		}
		return result;
	}
}
