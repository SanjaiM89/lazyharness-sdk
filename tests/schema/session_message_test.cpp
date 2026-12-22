#include <catch2/catch_test_macros.hpp>

#include "schema/session_message.hpp"

using namespace lazycode::schema;

TEST_CASE("Session.Message.Info round-trips user, assistant, compaction and idle", "[session-message]") {
  for (const Json &value : {
           Json{{"type", "user"}, {"id", "msg_abc"}, {"time", {{"created", 5}}}, {"text", "hi"}},
           Json{{"type", "assistant"},
                {"id", "msg_a"},
                {"time", {{"created", 1}, {"completed", 2}}},
                {"agent", "build"},
                {"model", {{"id", "m"}, {"providerID", "p"}}},
                {"content",
                 {Json{{"type", "text"}, {"text", "hi"}},
                  Json{{"type", "tool"},
                       {"id", "t"},
                       {"name", "read"},
                       {"state", {{"status", "completed"}, {"input", Json::object()}, {"content", {{{"type", "text"}, {"text", "ok"}}}}}},
                       {"time", {{"created", 1}}}}}}},
           Json{{"type", "compaction"},
                {"id", "msg_c"},
                {"time", {{"created", 1}}},
                {"status", "running"},
                {"reason", "auto"},
                {"summary", "s"}},
           Json{{"type", "idle"}, {"id", "msg_i"}, {"time", {{"created", 1}}}, {"outcome", "interrupted"}},
       }) {
    const auto decoded = decode<session_message::Info>(value);
    REQUIRE(decoded.hasValue());
    REQUIRE(encode(decoded.value()) == value);
  }
}

TEST_CASE("Session.Message.MediaInfo accepts media attachments", "[session-message]") {
  const Json value = {{"type", "user"},
                      {"id", "msg_abc"},
                      {"time", {{"created", 5}}},
                      {"text", "hi"},
                      {"files", Json::array()}};
  const auto decoded = decode<session_message::MediaInfo>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);
}

TEST_CASE("Session.Message.Info rejects unknown types", "[session-message]") {
  REQUIRE_FALSE(decode<session_message::Info>(Json{{"type", "nope"}, {"id", "msg_a"}, {"time", {{"created", 1}}}})
                    .hasValue());
  REQUIRE_FALSE(decode<session_message::Info>(Json{{"type", "user"}, {"id", "evt_a"}, {"time", {{"created", 1}}}, {"text", "x"}})
                    .hasValue());
}
