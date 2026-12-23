#include <catch2/catch_test_macros.hpp>

#include "schema/session_inbox.hpp"

using namespace lazycode::schema;
namespace inbox = lazycode::schema::session_inbox;

TEST_CASE("session inbox items omit the internal enqueue sequence", "[session-inbox]") {
  const Json value = {{"admittedSeq", 3},
                      {"id", "msg_pending"},
                      {"sessionID", "ses_pending"},
                      {"time", {{"created", 1}}},
                      {"type", "user"},
                      {"payload", {{"text", "hello"}}},
                      {"delivery", "steer"}};
  const auto decoded = decode<inbox::Info>(value);
  REQUIRE(decoded.hasValue());
  const Json expected = {{"id", "msg_pending"},
                         {"sessionID", "ses_pending"},
                         {"time", {{"created", 1}}},
                         {"type", "user"},
                         {"payload", {{"text", "hello"}}},
                         {"delivery", "steer"}};
  REQUIRE(encode(decoded.value()) == expected);
}

TEST_CASE("all session inbox item types accept both delivery modes", "[session-inbox]") {
  const Json base = {{"id", "msg_inbox"}, {"sessionID", "ses_inbox"}, {"time", {{"created", 1}}}};
  const Json movePayload = {{"location", {{"directory", "/project"}}}, {"projectID", "global"}};
  for (const char *delivery : {"steer", "queue"}) {
    const std::vector<Json> items = {
        {{"type", "user"}, {"payload", {{"text", "hello"}}}, {"delivery", delivery}},
        {{"type", "synthetic"}, {"payload", {{"text", "context"}}}, {"delivery", delivery}},
        {{"type", "compaction"}, {"payload", Json::object()}, {"delivery", delivery}},
        {{"type", "move"}, {"payload", movePayload}, {"delivery", delivery}},
    };
    for (const Json &item : items) {
      Json value = base;
      for (const auto &[key, field] : item.items()) value[key] = field;
      const auto decoded = decode<inbox::Info>(value);
      REQUIRE(decoded.hasValue());
      REQUIRE(encode(decoded.value()) == value);
    }
  }
}

TEST_CASE("session inbox synthetic payload omits absent optional fields", "[session-inbox]") {
  const inbox::SyntheticPayload payload{.text = "completed"};
  REQUIRE(encode(payload) == Json{{"text", "completed"}});
  const auto decoded = decode<inbox::SyntheticPayload>(Json{{"text", "completed"}});
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == payload);
}

TEST_CASE("session inbox item requires the nested payload object", "[session-inbox]") {
  const Json flat = {{"type", "user"}, {"text", "hello"}, {"delivery", "steer"}};
  REQUIRE_FALSE(decode<inbox::Item>(flat).hasValue());
  const Json badDelivery = {{"type", "user"}, {"payload", {{"text", "hello"}}}, {"delivery", "later"}};
  REQUIRE_FALSE(decode<inbox::Item>(badDelivery).hasValue());
}

TEST_CASE("session inbox media info carries server-side attachments", "[session-inbox]") {
  const Json value = {{"id", "msg_media"},
                      {"sessionID", "ses_media"},
                      {"time", {{"created", 1}}},
                      {"type", "user"},
                      {"payload",
                       {{"text", "hi"},
                        {"files",
                         Json::array({Json{{"data", "aGVsbG8="},
                                            {"mime", "text/plain"},
                                            {"source", {{"type", "inline"}}}}})}}},
                      {"delivery", "steer"}};
  const auto decoded = decode<inbox::MediaInfo>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);
}
