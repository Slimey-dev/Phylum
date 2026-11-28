
#ifndef _HTTP_ROUTER_HEADER
#define _HTTP_ROUTER_HEADER

// Include
#include "requestlog.h"
#include "uri.h"

#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/regex.hpp>
#include <vector>

// HTTP
namespace HTTP {
	class Session;

	// Response
	class Response {
		public:
			void set(boost::beast::http::field field, const std::string& value);

			std::string& body();

			boost::beast::http::status& result();
			boost::beast::http::verb& method();

			uint32_t& version();
			bool& keep_alive();

			// Why a request got what it got, for the log ("no file <path>"). Empty for a plain answer.
			std::string& note();

			// Returns the status it sent, which is a 404 when its file is missing.
			unsigned send(Session& session);

		private:
			std::map<boost::beast::http::field, std::string> mFields;
			std::string mBody;
			std::string mNote;

			boost::beast::http::status mResult;
			boost::beast::http::verb mMethod;

			uint32_t mVersion;

			bool mKeepAlive;
	};

	using RouteFn = std::function<void(Session&, Response&)>;

	// RoutePath
	class RoutePath {
		public:
			RoutePath(const std::string& path, boost::beast::http::verb method);
			RoutePath(std::string&& path, boost::beast::http::verb method);

			void set_function(RouteFn function);

			bool equals(const std::string& resource) const;

		private:
			void construct();

		private:
			boost::beast::http::verb mMethod;

			RouteFn mFunction;

			std::string mPath;
			boost::regex mRegExpr;

			friend class Router;
	};

	// Router
	class Router {
		public:
			bool run(Session& session, Response& response);

			void add(std::string path, std::initializer_list<boost::beast::http::verb> methods, RouteFn function);
			void add(std::string path, boost::beast::http::verb method, RouteFn function);

			// Every request the servers sharing this router answer.
			RequestLog& log() { return mLog; }

		private:
			std::vector<RoutePath> mRoutes;
			RequestLog mLog;
	};
}

#endif
