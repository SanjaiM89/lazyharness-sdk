#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "util/pty_protocol.hpp"

namespace {

namespace pty = lazycode::util::pty_protocol;

}  // namespace

TEST_CASE("drops invalid binary input frames and decodes valid ones", "[pty-protocol]") {
  REQUIRE(pty::decodeInput(std::string_view("ready")) == std::optional<std::string>("ready"));
  REQUIRE_FALSE(pty::decodeInput(std::vector<uint8_t>{0xff, 0xfe, 0xfd}).has_value());
  const std::string hello = "hello";
  REQUIRE(pty::decodeInput(std::vector<uint8_t>(hello.begin(), hello.end())) == std::optional<std::string>("hello"));
}

TEST_CASE("encodes the cursor as a 0x00-prefixed JSON control frame", "[pty-protocol]") {
  const auto frame = pty::metaFrame(42);
  REQUIRE(frame.front() == 0);
  const std::string json(frame.begin() + 1, frame.end());
  const auto parsed = lazycode::schema::Json::parse(json);
  REQUIRE(parsed == lazycode::schema::Json{{"cursor", 42}});
}

TEST_CASE("splits replay into bounded frames", "[pty-protocol]") {
  REQUIRE(pty::chunks("").empty());
  REQUIRE(pty::chunks("abc") == std::vector<std::string>{"abc"});
  const std::string big(pty::REPLAY_CHUNK + 1, 'x');
  const auto frames = pty::chunks(big);
  REQUIRE(frames.size() == 2);
  REQUIRE(frames[0].size() == pty::REPLAY_CHUNK);
  REQUIRE(frames[0] + frames[1] == big);
}
