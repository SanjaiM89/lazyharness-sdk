#include <catch2/catch_test_macros.hpp>

#include "schema/persistent_pty.hpp"

using namespace lazycode::schema;
namespace pp = lazycode::schema::persistent_pty;

TEST_CASE("PersistentPty.Info round-trips nullable fields", "[persistent-pty]") {
  const Json value = {{"id", "pty_test"},
                      {"title", "shell"},
                      {"command", "/bin/bash"},
                      {"args", Json::array()},
                      {"cwd", "/project"},
                      {"status", "running"},
                      {"pid", 123},
                      {"sessionID", "ses_test"},
                      {"userTitle", nullptr},
                      {"foregroundProcess", "bash"},
                      {"size", {{"cols", 80}, {"rows", 24}}},
                      {"output", {{"head", 0}, {"tail", 5}}}};
  const auto decoded = decode<pp::Info>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["size"]["cols"] = 0;
  REQUIRE_FALSE(decode<pp::Info>(bad).hasValue());
  bad = value;
  bad["output"]["head"] = -1;
  REQUIRE_FALSE(decode<pp::Info>(bad).hasValue());
  bad = value;
  bad.erase("userTitle");
  REQUIRE_FALSE(decode<pp::Info>(bad).hasValue());
}

TEST_CASE("PersistentPty inputs round-trip", "[persistent-pty]") {
  const Json create = {{"args", Json::array({"-l"})}, {"title", "shell"}, {"env", {{"TERM", "xterm"}}}};
  const auto decodedCreate = decode<pp::CreateInput>(create);
  REQUIRE(decodedCreate.hasValue());
  REQUIRE(encode(decodedCreate.value()) == create);

  const Json updateEmpty = Json::object();
  const auto decodedEmpty = decode<pp::UpdateInput>(updateEmpty);
  REQUIRE(decodedEmpty.hasValue());
  REQUIRE_FALSE(decodedEmpty.value().title.has_value());
  REQUIRE(encode(decodedEmpty.value()) == updateEmpty);

  const Json updateNull = {{"title", nullptr}};
  const auto decodedNull = decode<pp::UpdateInput>(updateNull);
  REQUIRE(decodedNull.hasValue());
  REQUIRE(decodedNull.value().title.has_value());
  REQUIRE_FALSE(decodedNull.value().title->has_value());
  REQUIRE(encode(decodedNull.value()) == updateNull);

  const Json handoff = {{"directory", "/project"}, {"instanceID", "i1"}, {"ticket", "t1"}, {"expiresAt", 42}};
  const auto decodedHandoff = decode<pp::Handoff>(handoff);
  REQUIRE(decodedHandoff.hasValue());
  REQUIRE(encode(decodedHandoff.value()) == handoff);
}

TEST_CASE("PersistentPty.Snapshot carries checkpoint bytes", "[persistent-pty]") {
  const Json value = {{"info",
                       {{"id", "pty_test"},
                        {"title", "shell"},
                        {"command", "/bin/bash"},
                        {"args", Json::array()},
                        {"cwd", "/project"},
                        {"status", "running"},
                        {"pid", 123},
                        {"sessionID", "ses_test"},
                        {"userTitle", nullptr},
                        {"foregroundProcess", nullptr},
                        {"size", {{"cols", 80}, {"rows", 24}}},
                        {"output", {{"head", 0}, {"tail", 0}}}}},
                      {"text", "hello"},
                      {"checkpoint", Json::array({0, 1, 255})},
                      {"cursor", {{"x", 1}, {"y", 2}}}};
  const auto decoded = decode<pp::Snapshot>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["checkpoint"] = Json::array({256});
  REQUIRE_FALSE(decode<pp::Snapshot>(bad).hasValue());
}

TEST_CASE("PersistentPty events decode their data", "[persistent-pty]") {
  REQUIRE(pp::events::Definitions().size() == 3);
  const Json removed = {{"sessionID", "ses_test"}, {"ptyID", "pty_test"}};
  const auto decoded = pp::events::Removed().decodeData(removed);
  REQUIRE(decoded.hasValue());
  REQUIRE(pp::events::Removed().encodeData(decoded.value()) == removed);
  REQUIRE_FALSE(pp::events::Removed().decodeData(Json{{"sessionID", "ses_test"}}).hasValue());
}
