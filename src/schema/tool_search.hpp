#pragma once

#include <asio.hpp>
#include <asio/experimental/cancellation_condition.hpp>
#include <asio/experimental/parallel_group.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "schema/environment.hpp"
#include "schema/tool.hpp"
#include "util/clock.hpp"
#include "util/result.hpp"

namespace lazycode::schema::tool_search {

// Mirrors core FileSystem's search bounds until core filesystem.ts is ported.
inline constexpr std::size_t DEFAULT_SEARCH_LIMIT = 100;
inline constexpr int64_t DEFAULT_SEARCH_TIMEOUT_MS = 30'000;

// Refuses a search where none can run yet: it needs a ripgrep binary the
// environment's spawner can start.
Result<void, tool::Error> available(bool hasRg, std::string_view environmentId);

// Environment.typeFollowing injected as a synchronous callback: returns the
// file type at `absolute` (following symlinks), or a FileError.
using TypeFollowing =
    std::function<Result<environment::FileType, environment::FileError>(const std::string &absolute)>;

// Environment.NotFound becomes a ToolFailure naming `display`; other errors
// pass through (typeFollowing itself normally turns WrongKind into its actual
// type).
using PathTypeError = std::variant<tool::Error, environment::WrongKind, environment::Failed>;

Result<environment::FileType, PathTypeError> pathType(const TypeFollowing &typeFollowing,
                                                       const std::string &absolute,
                                                       const std::string &display);

template <class T>
struct Bounded {
  std::vector<T> items;
  bool truncated = false;

  bool operator==(const Bounded &) const = default;
};

// A search's own error alongside the ToolFailure `bounded` produces on timeout.
template <class E>
using BoundedError =
    std::conditional_t<std::is_same_v<E, tool::Error>, tool::Error, std::variant<E, tool::Error>>;

namespace detail {

// Shared by awaited coroutines in parallel_group so one may finish without
// blocking on the other's result type.
template <class T>
asio::awaitable<std::optional<T>> asOptional(asio::awaitable<T> inner) {
  co_return std::optional<T>(co_await std::move(inner));
}

tool::Error timeoutFailure();

}  // namespace detail

// Fetches one result past the limit so truncation can be reported without a
// second search, timing out after DEFAULT_SEARCH_TIMEOUT_MS on `clock` (the
// system clock when empty).
template <class T, class E>
asio::awaitable<Result<Bounded<T>, BoundedError<E>>> bounded(
    std::size_t limit, std::function<asio::awaitable<Result<std::vector<T>, E>>(std::size_t)> search,
    util::Clock clock = {}, util::Duration timeout = util::Duration(DEFAULT_SEARCH_TIMEOUT_MS)) {
  using Out = Result<Bounded<T>, BoundedError<E>>;
  const auto executor = co_await asio::this_coro::executor;
  const util::Clock timerClock = clock.sleep ? clock : util::systemClock(executor);
  auto work = search(limit + 1);
  auto group = asio::experimental::make_parallel_group(
      asio::co_spawn(executor, detail::asOptional(std::move(work)), asio::deferred),
      asio::co_spawn(executor, timerClock.sleep(timeout), asio::deferred));
  const auto results = co_await group.async_wait(asio::experimental::wait_for_one(), asio::deferred);
  if (std::get<0>(results)[0] == 0) {
    auto result = std::move(*std::get<2>(results));
    if (!result.hasValue()) {
      if constexpr (std::is_same_v<E, tool::Error>) {
        co_return Out::err(std::move(result).error());
      } else {
        co_return Out::err(BoundedError<E>(std::move(result).error()));
      }
    }
    std::vector<T> items = std::move(result).value();
    const bool truncated = items.size() > limit;
    if (truncated) items.resize(limit);
    co_return Out::ok(Bounded<T>{std::move(items), truncated});
  }
  if constexpr (std::is_same_v<E, tool::Error>) {
    co_return Out::err(detail::timeoutFailure());
  } else {
    co_return Out::err(BoundedError<E>(detail::timeoutFailure()));
  }
}

}  // namespace lazycode::schema::tool_search
