#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>
#include <asio/experimental/parallel_group.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "schema/tool_search.hpp"
#include "util/clock.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::tool_search;
using lazycode::Result;
using lazycode::util::Duration;
using lazycode::util::ManualClock;

namespace {

template <class T>
asio::awaitable<std::optional<T>> asOptional(asio::awaitable<T> inner) {
  co_return std::optional<T>(co_await std::move(inner));
}

// Runs `work` and `driver` together, returning the work's result.
template <class T>
std::optional<T> drive(asio::io_context &context, asio::awaitable<T> work,
                       std::function<asio::awaitable<void>(std::function<bool()>)> driver) {
  context.restart();
  auto output = std::make_shared<std::optional<T>>();
  const auto done = [output] { return output->has_value(); };
  auto body = [&context, work = std::move(work), driver = std::move(driver), output,
               done]() mutable -> asio::awaitable<void> {
    auto group = asio::experimental::make_parallel_group(
        asio::co_spawn(context, asOptional(std::move(work)), asio::deferred),
        asio::co_spawn(context, driver(done), asio::deferred));
    const auto results = co_await group.async_wait(asio::experimental::wait_for_all(), asio::deferred);
    *output = std::move(*std::get<2>(results));
  };
  asio::co_spawn(context, body(), asio::detached);
  context.run();
  return *output;
}

}  // namespace

TEST_CASE("available refuses environments without ripgrep", "[tool-search]") {
  CHECK(DEFAULT_SEARCH_LIMIT == 100);
  CHECK(DEFAULT_SEARCH_TIMEOUT_MS == 30'000);

  const auto ok = available(true, "gpu");
  REQUIRE(ok.hasValue());

  const auto unavailable = available(false, "wrk_01JXYZ");
  REQUIRE(!unavailable.hasValue());
  CHECK(unavailable.error().message == "Search is not available on wrk_01JXYZ yet.");
  CHECK(unavailable.error().type == "Tool.Error");
}

TEST_CASE("pathType follows the search path and turns NotFound into a tool failure", "[tool-search]") {
  std::string seen;
  const TypeFollowing directory = [&](const std::string &absolute) {
    seen = absolute;
    return Result<environment::FileType, environment::FileError>::ok(environment::FileType::directory);
  };
  const auto found = pathType(directory, "/work/src", "src");
  REQUIRE(found.hasValue());
  CHECK(found.value() == environment::FileType::directory);
  CHECK(seen == "/work/src");

  const TypeFollowing missing = [](const std::string &absolute) {
    return Result<environment::FileType, environment::FileError>::err(environment::NotFound{absolute});
  };
  const auto notFound = pathType(missing, "/work/missing", "src/missing");
  REQUIRE(!notFound.hasValue());
  REQUIRE(std::holds_alternative<tool::Error>(notFound.error()));
  CHECK(std::get<tool::Error>(notFound.error()).message == "Search path does not exist: src/missing");

  const TypeFollowing wrongKind = [](const std::string &absolute) {
    return Result<environment::FileType, environment::FileError>::err(
        environment::WrongKind{absolute, environment::FileType::file});
  };
  const auto kind = pathType(wrongKind, "/work/file", "file");
  REQUIRE(!kind.hasValue());
  REQUIRE(std::holds_alternative<environment::WrongKind>(kind.error()));
  CHECK(std::get<environment::WrongKind>(kind.error()) ==
        environment::WrongKind{"/work/file", environment::FileType::file});

  const environment::Failed failure{.path = "/work", .cause = "link dropped", .transient = true};
  const TypeFollowing failed = [&](const std::string &) {
    return Result<environment::FileType, environment::FileError>::err(failure);
  };
  const auto propagated = pathType(failed, "/work", ".");
  REQUIRE(!propagated.hasValue());
  REQUIRE(std::holds_alternative<environment::Failed>(propagated.error()));
  CHECK(std::get<environment::Failed>(propagated.error()) == failure);
}

TEST_CASE("bounded fetches one result past the limit and reports truncation", "[tool-search]") {
  asio::io_context context;
  std::size_t requested = 0;
  const auto immediate = [](std::function<bool()>) -> asio::awaitable<void> { co_return; };

  const auto truncated = drive(
      context,
      bounded<int, std::string>(2, [&](std::size_t limit) -> asio::awaitable<Result<std::vector<int>, std::string>> {
        requested = limit;
        co_return Result<std::vector<int>, std::string>::ok({10, 20, 30});
      }),
      immediate);
  REQUIRE(truncated.has_value());
  REQUIRE(truncated->hasValue());
  CHECK(requested == 3);
  CHECK(truncated->value().items == std::vector<int>{10, 20});
  CHECK(truncated->value().truncated);

  requested = 0;
  const auto complete = drive(
      context,
      bounded<int, std::string>(5, [&](std::size_t limit) -> asio::awaitable<Result<std::vector<int>, std::string>> {
        requested = limit;
        co_return Result<std::vector<int>, std::string>::ok({1, 2});
      }),
      immediate);
  REQUIRE(complete.has_value());
  REQUIRE(complete->hasValue());
  CHECK(requested == 6);
  CHECK(complete->value().items == std::vector<int>{1, 2});
  CHECK_FALSE(complete->value().truncated);
}

TEST_CASE("bounded forwards the search's own error", "[tool-search]") {
  asio::io_context context;
  const auto immediate = [](std::function<bool()>) -> asio::awaitable<void> { co_return; };

  const auto searchError = drive(
      context,
      bounded<int, std::string>(3, [](std::size_t) -> asio::awaitable<Result<std::vector<int>, std::string>> {
        co_return Result<std::vector<int>, std::string>::err("search failed");
      }),
      immediate);
  REQUIRE(searchError.has_value());
  REQUIRE(!searchError->hasValue());
  REQUIRE(std::holds_alternative<std::string>(searchError->error()));
  CHECK(std::get<std::string>(searchError->error()) == "search failed");

  const auto toolError = drive(
      context,
      bounded<int, tool::Error>(3, [](std::size_t) -> asio::awaitable<Result<std::vector<int>, tool::Error>> {
        co_return Result<std::vector<int>, tool::Error>::err(tool::Error{.message = "tool failed"});
      }),
      immediate);
  REQUIRE(toolError.has_value());
  REQUIRE(!toolError->hasValue());
  CHECK(toolError->error().message == "tool failed");
}

TEST_CASE("bounded fails with the timeout message when the search takes too long", "[tool-search]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  std::size_t requested = 0;

  const auto timedOut = drive(
      context,
      bounded<int, std::string>(
          7,
          [&](std::size_t limit) -> asio::awaitable<Result<std::vector<int>, std::string>> {
            requested = limit;
            co_await clock->clock().sleep(Duration(60'000));
            co_return Result<std::vector<int>, std::string>::ok({1});
          },
          clock->clock()),
      [clock](std::function<bool()>) -> asio::awaitable<void> {
        for (int step = 0; step < 700; ++step) co_await clock->adjust(Duration(100));
      });
  REQUIRE(timedOut.has_value());
  REQUIRE(!timedOut->hasValue());
  REQUIRE(std::holds_alternative<tool::Error>(timedOut->error()));
  CHECK(std::get<tool::Error>(timedOut->error()).message ==
        "Search timed out after 30 seconds. Consider using a more specific path or pattern.");
  CHECK(requested == 8);
}
