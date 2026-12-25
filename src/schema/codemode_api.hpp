#pragma once

#include <string>
#include <string_view>

#include "util/result.hpp"

namespace lazycode::schema::codemode_api {

// Mirrors the TypeError thrown by the upstream `path` helper for a URL that
// does not name this server's API.
struct InvalidUri {
  static constexpr std::string_view type = "TypeError";

  std::string raw;

  std::string message() const;

  bool operator==(const InvalidUri &) const = default;
};

// The API path and query an `opencode:///api/...` URL names. Only that form is
// accepted: no host and nothing outside `/api/`.
Result<std::string, InvalidUri> path(std::string_view raw);

// Messages of the two fail-closed API services.
std::string_view unavailableMessage();
std::string_view disabledMessage();

}  // namespace lazycode::schema::codemode_api
