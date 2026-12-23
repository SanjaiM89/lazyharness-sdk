#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "ai/route/framing.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

using lazycode::ai::route::framing::ByteStream;
using lazycode::ai::schema::AIError;
using lazycode::ai::schema::InvalidOutput;

ByteStream bytes(std::vector<std::string> chunks) {
  return lazycode::util::fromArray<std::string, AIError>(std::move(chunks));
}

lazycode::Result<std::vector<std::string>, AIError> collect(ByteStream stream) {
  return runAwaitable(lazycode::util::runCollect(std::move(stream)));
}

const InvalidOutput *invalidOutput(const AIError &error) {
  return std::get_if<InvalidOutput>(&error.reason);
}

}  // namespace

TEST_CASE("sseFraming maps decoder failures to AI errors", "[framing]") {
  const auto result = collect(
      lazycode::ai::route::framing::sseFraming(bytes({"data: " + std::string(10 * 1024 * 1024, 'x')})));
  REQUIRE(!result);
  const auto *reason = invalidOutput(result.error());
  REQUIRE(reason != nullptr);
  REQUIRE(reason->route == "sse");
}

TEST_CASE("sseFraming ignores retry directives without ending the stream", "[framing]") {
  const auto result = collect(lazycode::ai::route::framing::sseFraming(
      bytes({"retry: 1000\n\n", "data: {\"first\":true}\n\n", "retry: 2000\n\n", "data: {\"second\":true}\n\n"})));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"{\"first\":true}", "{\"second\":true}"});
}

TEST_CASE("sseFraming preserves event data around retry directives", "[framing]") {
  const auto result = collect(lazycode::ai::route::framing::sseFraming(
      bytes({"event: update\ndata: first\n", "retry: 1000\n", "data: second\n\n"}), std::set<std::string>{"update"}));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"first\nsecond"});
}

TEST_CASE("sseFraming drops bare null frames and keeps other payloads", "[framing]") {
  const auto result = collect(lazycode::ai::route::framing::sseFraming(bytes({
      "data: {\"first\":true}\n\n"
      "data: null\n\n"
      "event: update\ndata: null\n\n"
      "data: \"null\"\n\n"
      "data: 0\n\n"
      "data: {\"second\":true}\n\n"
      "data: [DONE]\n\n"
      "data: null\n\n",
  })));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"{\"first\":true}", "\"null\"", "0", "{\"second\":true}"});
}

TEST_CASE("sseFraming drops keepalive comments sent as data and keeps other payloads", "[framing]") {
  const auto result = collect(lazycode::ai::route::framing::sseFraming(bytes({
      "data: {\"first\":true}\n\n"
      "data: : keepalive\n\n"
      ": keepalive\n\n"
      "data: : ping\n\n"
      "data: {\"second\":true}\n\n",
  })));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"{\"first\":true}", ": ping", "{\"second\":true}"});
}

TEST_CASE("sseWithDone retains the done sentinel", "[framing]") {
  const auto result = collect(lazycode::ai::route::framing::sseWithDone().frame(bytes({"data: [DONE]\n\n"})));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"[DONE]"});
}

TEST_CASE("sseEvents filters by event name and keeps a named done sentinel", "[framing]") {
  auto definition = lazycode::ai::route::framing::sseEvents({"update"});
  const auto result = collect(definition.frame(bytes({
      "event: update\ndata: [DONE]\n\n"
      "data: {\"x\":1}\n\n"
      "event: update\ndata: kept\n\n",
  })));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"[DONE]", "kept"});
}

TEST_CASE("lines framing emits non-blank lines", "[framing]") {
  const auto result = collect(lazycode::ai::route::framing::lines.frame(bytes({"a\n\n b\nc"})));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"a", " b", "c"});
}

TEST_CASE("document framing emits the whole body as one frame", "[framing]") {
  const auto result = collect(lazycode::ai::route::framing::document.frame(bytes({"{\"a\":", "1}"})));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"{\"a\":1}"});
}
