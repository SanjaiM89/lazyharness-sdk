#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <asio.hpp>

#include "platform/http_client.hpp"
#include "support/http_test_server.hpp"
#include "util/logging.hpp"
#include "util/observability.hpp"
#include "util/otlp.hpp"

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

struct EnvGuard {
  explicit EnvGuard(const char *name) : name_(name) {
    const char *value = std::getenv(name);
    if (value != nullptr) previous_ = std::string(value);
  }
  ~EnvGuard() {
    if (previous_) {
      ::setenv(name_, previous_->c_str(), 1);
    } else {
      ::unsetenv(name_);
    }
  }
  EnvGuard(const EnvGuard &) = delete;
  EnvGuard &operator=(const EnvGuard &) = delete;

  const char *name_;
  std::optional<std::string> previous_;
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

TEST_CASE("parses and decodes OTEL resource attributes", "[observability]") {
  const EnvGuard guard("OTEL_RESOURCE_ATTRIBUTES");
  ::setenv("OTEL_RESOURCE_ATTRIBUTES",
           "service.namespace=anomalyco,team=platform%2Cobservability,label=hello%3Dworld,key%2Fname=value%20here",
           1);

  const auto attributes = lazycode::util::otlp::resource().attributes;
  REQUIRE(attributes.at("service.namespace") == "anomalyco");
  REQUIRE(attributes.at("team") == "platform,observability");
  REQUIRE(attributes.at("label") == "hello=world");
  REQUIRE(attributes.at("key/name") == "value here");
}

TEST_CASE("drops OTEL resource attributes when any entry is invalid", "[observability]") {
  const EnvGuard guard("OTEL_RESOURCE_ATTRIBUTES");
  ::setenv("OTEL_RESOURCE_ATTRIBUTES", "service.namespace=anomalyco,broken", 1);

  const auto attributes = lazycode::util::otlp::resource().attributes;
  REQUIRE_FALSE(attributes.count("service.namespace"));
  REQUIRE(attributes.count("opencode.client"));
}

TEST_CASE("keeps built-in attributes when env values conflict", "[observability]") {
  const EnvGuard guard("OTEL_RESOURCE_ATTRIBUTES");
  ::setenv("OTEL_RESOURCE_ATTRIBUTES",
           "opencode.client=web,service.instance.id=override,service.namespace=anomalyco", 1);

  const lazycode::util::otlp::App app{.client = "cli", .version = "1.2.3", .channel = "beta"};
  const auto attributes = lazycode::util::otlp::resource(app).attributes;
  REQUIRE(attributes.at("opencode.client") == "cli");
  REQUIRE(attributes.at("service.namespace") == "anomalyco");
  REQUIRE(attributes.at("service.instance.id") != "override");
  const std::string run = attributes.at("opencode.run");
  REQUIRE(run.size() == 8);
  REQUIRE(std::all_of(run.begin(), run.end(),
                      [](unsigned char letter) { return std::isxdigit(letter) != 0; }));
  for (char letter : run) REQUIRE_FALSE(std::isupper(static_cast<unsigned char>(letter)));
}

TEST_CASE("falls back to local logging when OTLP initialization fails", "[observability]") {
  const TempHome home;
  asio::io_context context;
  lazycode::platform::HttpClient client(context.get_executor());

  const EnvGuard endpoint("OTEL_EXPORTER_OTLP_ENDPOINT");
  const EnvGuard headers("OTEL_EXPORTER_OTLP_HEADERS");
  ::setenv("OTEL_EXPORTER_OTLP_ENDPOINT", "://invalid", 1);
  ::unsetenv("OTEL_EXPORTER_OTLP_HEADERS");

  const auto layer = lazycode::util::observability::makeLayer(client);
  REQUIRE(layer.loggers.size() == 2);
  REQUIRE_FALSE(layer.tracer.has_value());
}

TEST_CASE("file logger appends concurrent runs with a run on every line", "[observability]") {
  const TempHome home;
  const std::filesystem::path file = home.path / "opencode.log";
  const auto write = [&](const std::string &runId) {
    auto sink = lazycode::util::logging::fileLogger(file.string(), runId);
    for (int index = 0; index < 50; ++index) {
      lazycode::util::logging::Record record;
      record.message = "entry-" + std::to_string(index);
      sink(record);
    }
  };
  std::thread first(write, "run-a");
  std::thread second(write, "run-b");
  first.join();
  second.join();

  std::ifstream stream(file);
  std::vector<std::string> lines;
  for (std::string line; std::getline(stream, line);) lines.push_back(line);
  REQUIRE(lines.size() == 100);
  size_t firstCount = 0;
  size_t secondCount = 0;
  for (const auto &line : lines) {
    REQUIRE(line.starts_with("timestamp="));
    REQUIRE(line.find(" level=INFO ") != std::string::npos);
    REQUIRE(line.find(" fiber=") == std::string::npos);
    REQUIRE_FALSE(line.starts_with("{"));
    if (line.find("run=run-a") != std::string::npos) firstCount++;
    if (line.find("run=run-b") != std::string::npos) secondCount++;
  }
  REQUIRE(firstCount == 50);
  REQUIRE(secondCount == 50);
}

TEST_CASE("file logger flattens nested objects", "[observability]") {
  const TempHome home;
  const std::filesystem::path file = home.path / "opencode.log";
  auto sink = lazycode::util::logging::fileLogger(file.string(), "run-a");

  lazycode::util::logging::Record record;
  record.message = lazycode::schema::Json::array(
      {"request complete",
       lazycode::schema::Json{{"request", {{"method", "GET"}, {"timing", {{"duration", 42}}}}},
                              {"tags", lazycode::schema::Json::array({"api", "test"})}}});
  record.annotations = lazycode::schema::Json{{"session", {{"id", "session-1"}}}};
  sink(record);

  std::ifstream stream(file);
  std::string line;
  std::getline(stream, line);
  REQUIRE(line.find("message=\"request complete\"") != std::string::npos);
  REQUIRE(line.find("request.method=GET") != std::string::npos);
  REQUIRE(line.find("request.timing.duration=42") != std::string::npos);
  REQUIRE(line.find("tags=\"[\\\"api\\\",\\\"test\\\"]\"") != std::string::npos);
  REQUIRE(line.find("session.id=session-1") != std::string::npos);
  REQUIRE(line.find("request={") == std::string::npos);
}
