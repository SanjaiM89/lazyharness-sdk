#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ai/route/auth.hpp"
#include "ai/secret.hpp"

namespace lazycode::ai::auth_source {

// Where a provider's credential comes from, as plain data. A provider makes
// one when it is called and every model it builds shares it; environment
// variables are read when a request is sent.
struct Source {
  enum class Type { env, key, none, custom };

  Type type = Type::none;
  std::vector<std::string> vars;
  std::optional<Secret> key;
  // The handler behind a custom source: signing, OAuth or bearer tokens.
  std::optional<route::auth::Definition> handler;
};

// A source whose handler signs or authorizes each request itself.
Source custom(route::auth::Definition handler);

// The handler behind a custom source.
std::optional<route::auth::Definition> handlerOf(const Source &source);

// What an API's own auth implies without a key: its environment variables or
// its handler.
Source sourceOf(const std::optional<route::auth::Authentication> &auth);

}  // namespace lazycode::ai::auth_source
