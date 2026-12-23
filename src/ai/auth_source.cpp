#include "ai/auth_source.hpp"

#include <utility>

namespace lazycode::ai::auth_source {

Source custom(route::auth::Definition handler) {
  Source source;
  source.type = Source::Type::custom;
  source.handler = std::move(handler);
  return source;
}

std::optional<route::auth::Definition> handlerOf(const Source &source) {
  if (source.type != Source::Type::custom) return std::nullopt;
  return source.handler;
}

Source sourceOf(const std::optional<route::auth::Authentication> &auth) {
  if (!auth) return Source{};
  if (const auto *apiKey = std::get_if<route::auth::ApiKey>(&*auth)) {
    Source source;
    source.type = Source::Type::env;
    source.vars = apiKey->env;
    return source;
  }
  return custom(std::get<route::auth::Definition>(*auth));
}

}  // namespace lazycode::ai::auth_source
