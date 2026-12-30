#include "server/location.hpp"

#include <filesystem>
#include <system_error>

#include "schema/session_id.hpp"
#include "server/handlers/session_error.hpp"
#include "util/js_text.hpp"
#include "util/url.hpp"

namespace lazycode::server::location {

namespace {

std::string rawFallback() {
  std::error_code ignored;
  const auto path = std::filesystem::current_path(ignored);
  return ignored ? std::string() : path.string();
}

// decodeURIComponent: percent decoding that rejects malformed escapes and
// invalid or replacement-round-tripping UTF-8, returning the raw input.
std::string decodeComponentOrRaw(const std::string &input) {
  const auto hex = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };

  std::string out;
  out.reserve(input.size());
  for (std::size_t index = 0; index < input.size(); ++index) {
    if (input[index] != '%') {
      out.push_back(input[index]);
      continue;
    }
    if (index + 2 >= input.size()) return input;
    const int high = hex(input[index + 1]);
    const int low = hex(input[index + 2]);
    if (high < 0 || low < 0) return input;
    out.push_back(static_cast<char>((high << 4) | low));
    index += 2;
  }
  if (util::utf16ToUtf8(util::utf8ToUtf16(out)) != out) return input;
  return out;
}

std::optional<std::string> requestQueryDirectory(const std::string &url) {
  std::optional<util::Url> parsed = util::Url::parse(url);
  if (!parsed) {
    std::string resolved = "http://localhost/";
    if (!url.empty() && (url[0] == '/' || url[0] == '?' || url[0] == '#')) resolved = "http://localhost" + url;
    else resolved += url;
    parsed = util::Url::parse(resolved);
  }
  if (!parsed) return std::nullopt;
  auto value = parsed->getSearchParam("location[directory]");
  if (!value || value->empty()) return std::nullopt;
  return value;
}

}  // namespace

protocol::LocationNotFoundError locationError(const DirectoryNotFound &error) {
  return protocol::LocationNotFoundError{schema::location::PublicRef{error.directory},
                                         "Location not found: " + error.directory};
}

SessionInfoOutcome sessionInfo(const SessionLookup &sessions, const schema::Json &sessionID) {
  if (!sessionID.is_string()) {
    return protocol::InvalidRequestError{"Invalid session ID", std::nullopt, "sessionID"};
  }
  const auto id = schema::session_id::decode(sessionID.get<std::string>());
  if (!id) return protocol::InvalidRequestError{"Invalid session ID", std::nullopt, "sessionID"};

  const auto info = sessions ? sessions(*id) : std::nullopt;
  if (!info) {
    return session_error::missingSession(session_error::SessionNotFound{*id});
  }
  return *info;
}

std::string currentDirectory() { return rawFallback(); }

schema::location::Ref requestRef(const Request &request, const std::string &fallback) {
  std::string directory;
  if (const auto query = requestQueryDirectory(request.url)) {
    directory = *query;
  } else {
    const auto header = request.headers.find("x-opencode-directory");
    if (header != request.headers.end() && !header->second.empty()) {
      directory = decodeComponentOrRaw(header->second);
    } else {
      directory = fallback;
    }
  }
  return schema::location::Ref{directory, std::nullopt};
}

schema::location::Ref requestRef(const Request &request) { return requestRef(request, rawFallback()); }

}  // namespace lazycode::server::location
