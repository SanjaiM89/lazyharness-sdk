#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>
#include <vector>

#include "sdk/logging.hpp"

using namespace lazycode::sdk::logging;

TEST_CASE("maps Effect log levels to SDK log levels", "[sdk-logging]") {
  std::vector<LogEntry> entries;
  const Layer logger = layer(LogOptions{LogLevel::trace, [&](const LogEntry &entry) { entries.push_back(entry); }});

  const std::vector<std::pair<std::string, std::string>> messages{
      {"Trace", "trace"}, {"Debug", "debug"}, {"Info", "info"},
      {"Warn", "warn"},   {"Error", "error"}, {"Fatal", "fatal"}};
  for (const auto &[level, message] : messages) {
    StructuredLog log;
    log.level = level;
    log.message = Json::array({message});
    logger.handle(log);
  }

  REQUIRE(entries.size() == 6);
  REQUIRE(entries[0].level == LogLevel::trace);
  REQUIRE(entries[1].level == LogLevel::debug);
  REQUIRE(entries[2].level == LogLevel::info);
  REQUIRE(entries[3].level == LogLevel::warn);
  REQUIRE(entries[4].level == LogLevel::error);
  REQUIRE(entries[5].level == LogLevel::fatal);
  REQUIRE(entries[5].message == "fatal");
  REQUIRE(logger.minimumLevel == LogLevel::trace);
}

TEST_CASE("merges annotations, details, spans, data, and causes", "[sdk-logging]") {
  StructuredLog detailsLog;
  detailsLog.level = "Info";
  detailsLog.message = Json::array({"hello", Json{{"a", 1}, {"cause", "boom"}}});
  detailsLog.annotations = Json{{"sessionID", "ses_1"}};
  detailsLog.spans = Json{{"trace", "t1"}};
  const auto parsed = makeEntry(detailsLog);
  REQUIRE(parsed.has_value());
  REQUIRE(parsed->message == "hello");
  REQUIRE(parsed->attributes == Json{{"sessionID", "ses_1"}, {"a", 1}, {"spans", {{"trace", "t1"}}}});
  REQUIRE(parsed->cause == Json("boom"));

  StructuredLog dataLog;
  dataLog.level = "Warn";
  dataLog.message = Json::array({"msg", 42});
  const auto dataEntry = makeEntry(dataLog);
  REQUIRE(dataEntry.has_value());
  REQUIRE(dataEntry->attributes == Json{{"data", 42}});
  REQUIRE_FALSE(dataEntry->cause.has_value());

  StructuredLog explicitCause;
  explicitCause.level = "Error";
  explicitCause.message = Json::array({"oops", Json{{"cause", "detail"}}});
  explicitCause.cause = Json("primary");
  REQUIRE(makeEntry(explicitCause)->cause == Json("primary"));

  StructuredLog unknown;
  unknown.level = "Notice";
  REQUIRE_FALSE(makeEntry(unknown).has_value());

  const Layer swallowing = layer(LogOptions{std::nullopt, [](const LogEntry &) { throw std::runtime_error("host"); }});
  swallowing.handle(detailsLog);  // must not throw
  REQUIRE(swallowing.minimumLevel == LogLevel::info);
}
