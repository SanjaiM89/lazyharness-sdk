#include "server/middleware/defect_response.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

#include "schema/storage_failure.hpp"
#include "server/request_tracing.hpp"
#include "util/uuid.hpp"

namespace lazycode::server::middleware::defect_response {
namespace {

int hexValue(char character) {
  if (character >= '0' && character <= '9') return character - '0';
  if (character >= 'a' && character <= 'f') return character - 'a' + 10;
  if (character >= 'A' && character <= 'F') return character - 'A' + 10;
  return -1;
}

// Query parameter decoding: percent escapes become bytes and '+' is a space.
std::string decodeName(std::string_view name) {
  std::string out;
  out.reserve(name.size());
  for (std::size_t index = 0; index < name.size(); ++index) {
    const char character = name[index];
    if (character == '+') {
      out.push_back(' ');
      continue;
    }
    if (character == '%' && index + 2 < name.size()) {
      const int high = hexValue(name[index + 1]);
      const int low = hexValue(name[index + 2]);
      if (high >= 0 && low >= 0) {
        out.push_back(static_cast<char>((high << 4) | low));
        index += 2;
        continue;
      }
    }
    out.push_back(character);
  }
  return out;
}

std::string redactUserinfo(std::string_view base) {
  const std::size_t scheme = base.find("//");
  if (scheme == std::string_view::npos) return std::string(base);
  const std::size_t authorityStart = scheme + 2;
  const std::size_t authorityEnd = base.find_first_of("/?#", authorityStart);
  const std::size_t end = authorityEnd == std::string_view::npos ? base.size() : authorityEnd;
  const std::string_view authority = base.substr(authorityStart, end - authorityStart);
  const std::size_t at = authority.rfind('@');
  if (at == std::string_view::npos) return std::string(base);
  std::string out(base.substr(0, authorityStart));
  out += "REDACTED:REDACTED";
  out += authority.substr(at);
  out.append(base.substr(end));
  return out;
}

std::string redactQuery(std::string_view query, const std::vector<std::string_view> &names) {
  std::string out;
  std::size_t start = 0;
  while (start <= query.size()) {
    const std::size_t ampersand = query.find('&', start);
    const std::size_t end = ampersand == std::string_view::npos ? query.size() : ampersand;
    const std::string_view part = query.substr(start, end - start);
    if (!part.empty()) {
      const std::size_t equals = part.find('=');
      const std::string_view rawName = equals == std::string_view::npos ? part : part.substr(0, equals);
      const std::string name = decodeName(rawName);
      const bool redact = std::any_of(names.begin(), names.end(), [&name](std::string_view candidate) {
        return name == candidate;
      });
      if (redact) {
        out.append(rawName);
        out += "=";
        out += REDACTED;
      } else {
        out.append(part);
      }
    }
    if (ampersand == std::string_view::npos) break;
    out.push_back('&');
    start = end + 1;
  }
  return out;
}

std::string makeRef() { return "err_" + util::uuid().substr(0, 8); }

std::string resolvedRef(const RefFactory &factory) { return factory ? factory() : makeRef(); }

}  // namespace

std::string redactUrl(std::string_view url, const std::vector<std::string_view> &names) {
  const std::size_t hash = url.find('#');
  const std::string_view beforeHash = url.substr(0, hash);
  const std::string_view fragment = hash == std::string_view::npos ? std::string_view{} : url.substr(hash);
  const std::size_t question = beforeHash.find('?');
  const std::string_view path = beforeHash.substr(0, question);
  std::string out = redactUserinfo(path);
  if (question != std::string_view::npos) {
    out.push_back('?');
    out += redactQuery(beforeHash.substr(question + 1), names);
  }
  out.append(fragment);
  return out;
}

std::string redactUrl(std::string_view url) {
  return redactUrl(url, request_tracing::redactedUrlParams());
}

std::optional<Applied> apply(const Input &input, RefFactory makeRef) {
  if (input.status != 500 || input.bodyTag != "Empty") return std::nullopt;
  Applied applied;
  const std::string ref = resolvedRef(makeRef);
  const std::optional<std::string> storageMessage = schema::storage_failure::message(input.cause);
  applied.error = protocol::UnknownError{storageMessage ? *storageMessage : DEFAULT_MESSAGE, ref};
  applied.status = 500;

  schema::Json annotations = schema::Json::object();
  annotations["ref"] = ref;
  annotations["route"] = input.method + " " + redactUrl(input.url);
  applied.log.level = "ERROR";
  applied.log.message = "request failed";
  applied.log.cause = schema::Json{{"storage", storageMessage ? schema::Json(*storageMessage) : schema::Json(nullptr)}};
  applied.log.annotations = std::move(annotations);
  return applied;
}

}  // namespace lazycode::server::middleware::defect_response
