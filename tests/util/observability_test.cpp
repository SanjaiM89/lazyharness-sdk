#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

#include <asio.hpp>

#include "platform/http_client.hpp"
#include "support/http_test_server.hpp"
#include "util/observability.hpp"

namespace {

namespace fs = std::filesystem;

struct TempHome {
  fs::path path = fs::temp_directory_path() / ("lazycode-observability-test-" + std::to_string(::getpid()));

  TempHome() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
    fs::create_directories(path);
    ::setenv("OPENCODE_TEST_HOME", path.c_str(), 1);
  }
  ~TempHome() {
    ::unsetenv("OPENCODE_TEST_HOME");
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
  TempHome(const TempHome &) = delete;
  TempHome &operator=(const TempHome &) = delete;
};

}  // namespace

TEST_CASE("no endpoint keeps the local loggers", "[observability]") {
  const TempHome home;
  asio::io_context context;
  lazycode::platform::HttpClient client(context.get_executor());

  const auto layer = lazycode::util::observability::makeLayer(client, {});

  REQUIRE(layer.loggers.size() == 2);
  REQUIRE_FALSE(layer.tracer.has_value());
}

TEST_CASE("an endpoint adds OTLP loggers and the tracer", "[observability]") {
  const TempHome home;
  asio::io_context context;
  std::vector<std::string> paths;
  TestServer server(context, [&](std::string raw) -> asio::awaitable<std::string> {
    paths.push_back(parseRequest(raw).target);
    co_return respond(200, "{}");
  });
  lazycode::platform::HttpClient client(context.get_executor());

  auto layer = lazycode::util::observability::makeLayer(client, {.endpoint = server.origin()});
  REQUIRE(layer.loggers.size() == 3);
  REQUIRE(layer.tracer.has_value());

  lazycode::util::logging::Record record;
  record.message = "hi";
  layer.loggers.back()(record);
  context.run();

  REQUIRE(paths == std::vector<std::string>{"/v1/logs"});
}
