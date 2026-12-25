#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "schema/mcp_event_stream.hpp"

using namespace lazycode::schema;
namespace mes = lazycode::schema::mcp_event_stream;

TEST_CASE("MCP event stream reopen backoff grows from one to thirty seconds", "[mcp-event-stream]") {
  REQUIRE(mes::reopenBaseDelayMs(0) == 1000);
  REQUIRE(mes::reopenBaseDelayMs(1) == 2000);
  REQUIRE(mes::reopenBaseDelayMs(2) == 4000);
  REQUIRE(mes::reopenBaseDelayMs(3) == 8000);
  REQUIRE(mes::reopenBaseDelayMs(4) == 16000);
  REQUIRE(mes::reopenBaseDelayMs(5) == 30000);
  REQUIRE(mes::reopenBaseDelayMs(50) == 30000);

  mes::Reopen schedule([] { return 0.8; });
  REQUIRE(schedule.nextDelayMs() == 800);
  REQUIRE(schedule.nextDelayMs() == 1600);
  REQUIRE(schedule.nextDelayMs() == 3200);
  REQUIRE(schedule.nextDelayMs() == 6400);
  REQUIRE(schedule.nextDelayMs() == 12800);
  REQUIRE(schedule.nextDelayMs() == 24000);
  REQUIRE(schedule.nextDelayMs() == 24000);
  REQUIRE(schedule.attempt() == 7);
  schedule.reset();
  REQUIRE(schedule.attempt() == 0);
  REQUIRE(schedule.nextDelayMs() == 800);

  mes::Reopen random;
  for (int index = 0; index < 20; ++index) {
    const uint64_t attempt = static_cast<uint64_t>(index);
    const int64_t base = mes::reopenBaseDelayMs(attempt);
    const int64_t delay = random.nextDelayMs();
    REQUIRE(delay >= static_cast<int64_t>(static_cast<double>(base) * 0.8));
    REQUIRE(delay <= static_cast<int64_t>(static_cast<double>(base) * 1.2));
  }
}

TEST_CASE("MCP event stream errors round-trip their tagged shapes", "[mcp-event-stream]") {
  const mes::EventStreamRejectedError rejected{"docs", -32602, "unknown event"};
  REQUIRE(encode(rejected) == Json{{"_tag", "MCP.EventStreamRejectedError"},
                                   {"server", "docs"},
                                   {"code", -32602},
                                   {"message", "unknown event"}});
  REQUIRE(decode<mes::EventStreamRejectedError>(encode(rejected)).value() == rejected);
  REQUIRE_FALSE(decode<mes::EventStreamRejectedError>(Json{{"_tag", "MCP.EventStreamTerminatedError"},
                                                           {"server", "docs"},
                                                           {"code", 1},
                                                           {"message", "wrong"}})
                  .hasValue());
  REQUIRE_FALSE(decode<mes::EventStreamRejectedError>(
                   Json{{"_tag", "MCP.EventStreamRejectedError"}, {"server", "docs"}, {"message", "missing code"}})
                  .hasValue());

  const mes::EventStreamTerminatedError plain{"docs", 1000, "removed", std::nullopt};
  REQUIRE(encode(plain) == Json{{"_tag", "MCP.EventStreamTerminatedError"},
                                {"server", "docs"},
                                {"code", 1000},
                                {"message", "removed"}});
  REQUIRE(decode<mes::EventStreamTerminatedError>(encode(plain)).value() == plain);

  const mes::EventStreamTerminatedError withData{"docs", 1000, "removed", Json{{"reason", "revoked"}}};
  REQUIRE(decode<mes::EventStreamTerminatedError>(encode(withData)).value() == withData);

  const Json nullData{{"_tag", "MCP.EventStreamTerminatedError"},
                      {"server", "docs"},
                      {"code", 1000},
                      {"message", "removed"},
                      {"data", nullptr}};
  const auto decodedNull = decode<mes::EventStreamTerminatedError>(nullData);
  REQUIRE(decodedNull.hasValue());
  REQUIRE(decodedNull.value().data.has_value());
  REQUIRE(decodedNull.value().data->is_null());
  REQUIRE(encode(decodedNull.value()) == nullData);
}
