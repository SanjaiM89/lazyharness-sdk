#include <catch2/catch_test_macros.hpp>

#include "schema/permission_v1.hpp"

using namespace lazycode::schema;
namespace pv1 = lazycode::schema::permission_v1;

TEST_CASE("PermissionV1 request and reply shapes round-trip", "[permission-v1]") {
  const Json request = {{"id", "per_test"},
                        {"sessionID", "ses_test"},
                        {"permission", "read"},
                        {"patterns", Json::array({"*"} )},
                        {"metadata", Json::object()},
                        {"always", Json::array({"*.txt"})},
                        {"tool", {{"messageID", "msg_1"}, {"callID", "call_1"}}}};
  const auto decoded = decode<pv1::Request>(request);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == request);

  const Json ask = {{"sessionID", "ses_test"},
                    {"permission", "read"},
                    {"patterns", Json::array()},
                    {"metadata", Json::object()},
                    {"always", Json::array()},
                    {"ruleset", Json::array({Json{{"permission", "read"}, {"pattern", "*"}, {"action", "allow"}}})}};
  const auto decodedAsk = decode<pv1::AskInput>(ask);
  REQUIRE(decodedAsk.hasValue());
  REQUIRE(encode(decodedAsk.value()) == ask);

  const Json reply = {{"requestID", "per_test"}, {"reply", "always"}, {"message", "ok"}};
  const auto decodedReply = decode<pv1::ReplyInput>(reply);
  REQUIRE(decodedReply.hasValue());
  REQUIRE(encode(decodedReply.value()) == reply);
}

TEST_CASE("PermissionV1 events decode their data", "[permission-v1]") {
  REQUIRE(pv1::events::Definitions().size() == 2);
  const Json asked = {{"id", "per_test"},
                      {"sessionID", "ses_test"},
                      {"permission", "read"},
                      {"patterns", Json::array()},
                      {"metadata", Json::object()},
                      {"always", Json::array()}};
  const auto decoded = pv1::events::Asked().decodeData(asked);
  REQUIRE(decoded.hasValue());
  REQUIRE(pv1::events::Asked().encodeData(decoded.value()) == asked);

  const Json replied = {{"sessionID", "ses_test"}, {"requestID", "per_test"}, {"reply", "reject"}};
  const auto decodedReplied = pv1::events::Replied().decodeData(replied);
  REQUIRE(decodedReplied.hasValue());
  REQUIRE(pv1::events::Replied().encodeData(decodedReplied.value()) == replied);

  Json bad = replied;
  bad["reply"] = "shrug";
  REQUIRE_FALSE(pv1::events::Replied().decodeData(bad).hasValue());
  REQUIRE(pv1::isValidID(pv1::ascending()));
  REQUIRE_FALSE(pv1::isValidID("nope"));
}
