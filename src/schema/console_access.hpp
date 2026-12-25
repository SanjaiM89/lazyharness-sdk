#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/credential.hpp"

namespace lazycode::schema::console_access {

constexpr std::string_view defaultServer = "https://opencode.ai/console";

// The OpenCode Console a credential signed in to. Credentials saved with the
// retired console.opencode.ai host are rewritten path-for-path onto the
// default server, including when only their host was saved.
std::string server(const credential::Value &value);

// Authenticates a Console request as the credential's member, in the workspace
// the sign-in chose.
using KeyOrOAuth = std::variant<credential::Key, credential::OAuth>;
std::map<std::string, std::string> headers(const KeyOrOAuth &value);

// One request to Console: a byte upload sends application/octet-stream, any
// other body sends JSON. Accepts JSON by default; caller headers can override
// it, while a body's content type replaces any caller-provided one.
struct RequestInput {
  std::string url;
  std::map<std::string, std::string> headers;
  std::string method = "GET";
  std::optional<std::variant<std::vector<uint8_t>, Json>> body;
};

struct Request {
  std::string method;
  std::string url;
  std::map<std::string, std::string> headers;
  std::optional<std::variant<std::vector<uint8_t>, Json>> body;

  bool operator==(const Request &) const = default;
};

Request buildRequest(const RequestInput &input);

// The refusal Console answered with, when it sent readable JSON that satisfies
// the expected value or codec.
std::optional<Json> problem(std::string_view body);
template <class T>
std::optional<T> problem(std::string_view body) {
  auto parsed = problem(body);
  if (!parsed) return std::nullopt;
  auto decoded = decode<T>(*parsed);
  if (!decoded) return std::nullopt;
  return decoded.value();
}

}  // namespace lazycode::schema::console_access
