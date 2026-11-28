#ifndef _HTTP_REQUESTLOG_HEADER
#define _HTTP_REQUESTLOG_HEADER

// Include
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

// HTTP
namespace HTTP {
	// RequestLog
	// What the HTTP servers print about the requests they answer. A failure (400 or more) is always a
	// line, and so is a success with a note, such as a creature image that fell back to default.png.
	// Other successes are counted by kind, the first part of the path (with the api's method), and
	// printed at 1, 10, 100 and so on, so the log shows images were served without a line per file.
	class RequestLog {
		public:
			std::optional<std::string> Record(std::string_view method, std::string_view target, unsigned status,
				std::string_view note);

			// "template_png", or "recap/api api.game.registration" for an api call.
			static std::string KindOf(std::string_view target);

			// What a line names the request by: its path, and the api's method if it has one. The rest
			// of the query is left out, because the Register page sends its password in it.
			static std::string Describe(std::string_view target);

		private:
			static std::string_view MethodOf(std::string_view query);

		private:
			std::mutex mMutex;
			std::map<std::string, uint64_t> mServed;
	};
}

#endif
