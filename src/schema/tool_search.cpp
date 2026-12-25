#include "schema/tool_search.hpp"

#include <string>
#include <utility>
#include <variant>

namespace lazycode::schema::tool_search {

namespace detail {

tool::Error timeoutFailure() {
  return tool::Error{.message = "Search timed out after " +
                                 std::to_string(DEFAULT_SEARCH_TIMEOUT_MS / 1'000) +
                                 " seconds. Consider using a more specific path or pattern."};
}

}  // namespace detail

Result<void, tool::Error> available(bool hasRg, std::string_view environmentId) {
  if (hasRg) return Result<void, tool::Error>::ok();
  return Result<void, tool::Error>::err(
      tool::Error{.message = "Search is not available on " + std::string(environmentId) + " yet."});
}

Result<environment::FileType, PathTypeError> pathType(const TypeFollowing &typeFollowing,
                                                       const std::string &absolute,
                                                       const std::string &display) {
  auto result = typeFollowing(absolute);
  if (result.hasValue()) {
    return Result<environment::FileType, PathTypeError>::ok(result.value());
  }
  auto error = std::move(result).error();
  if (std::holds_alternative<environment::NotFound>(error)) {
    return Result<environment::FileType, PathTypeError>::err(PathTypeError(
        std::in_place_index<0>, tool::Error{.message = "Search path does not exist: " + display}));
  }
  if (std::holds_alternative<environment::WrongKind>(error)) {
    return Result<environment::FileType, PathTypeError>::err(
        PathTypeError(std::in_place_index<1>, std::get<environment::WrongKind>(std::move(error))));
  }
  return Result<environment::FileType, PathTypeError>::err(
      PathTypeError(std::in_place_index<2>, std::get<environment::Failed>(std::move(error))));
}

}  // namespace lazycode::schema::tool_search
