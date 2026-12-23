#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>
#include <vector>

#include "util/sse.hpp"

namespace {

using lazycode::util::sse::Event;
using lazycode::util::sse::Options;
using lazycode::util::sse::Parser;
using lazycode::util::sse::Parsed;
using lazycode::util::sse::Retry;

struct Collected {
  std::vector<Parsed> parsed;
  std::optional<lazycode::util::sse::Error> error;
};

Collected feed(const std::vector<std::string> &chunks, Options options = {}) {
  Collected out;
  Parser parser([&out](const Parsed &event) { out.parsed.push_back(event); }, options);
  for (const auto &chunk : chunks) {
    out.error = parser.feed(chunk);
    if (out.error) break;
  }
  return out;
}

const Event &eventAt(const Collected &collected, std::size_t index) {
  REQUIRE(index < collected.parsed.size());
  return std::get<Event>(collected.parsed[index]);
}

}  // namespace

TEST_CASE("parses data lines into events", "[sse]") {
  const auto collected = feed({"data: hello\ndata: world\n\n"});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 1);
  const auto &event = eventAt(collected, 0);
  REQUIRE(event.data == "hello\nworld");
  REQUIRE(event.event == "message");
  REQUIRE(!event.id.has_value());
}

TEST_CASE("joins lines split across chunks", "[sse]") {
  const auto collected = feed({"data: hel", "lo\n\n"});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 1);
  REQUIRE(eventAt(collected, 0).data == "hello");
}

TEST_CASE("handles a CRLF split across chunks", "[sse]") {
  const auto collected = feed({"data: first\r", "\ndata: second\r\n\r\n"});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 1);
  REQUIRE(eventAt(collected, 0).data == "first\nsecond");
}

TEST_CASE("ignores comments", "[sse]") {
  const auto collected = feed({": comment\n\ndata: x\n\n"});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 1);
  REQUIRE(eventAt(collected, 0).data == "x");
}

TEST_CASE("reports retry directives with the last event id", "[sse]") {
  const auto collected = feed({"id: 7\nretry: 1500\ndata: x\n\n"});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 2);
  const auto &retry = std::get<Retry>(collected.parsed[0]);
  REQUIRE(retry.duration == std::chrono::milliseconds(1500));
  REQUIRE(retry.lastEventId == "7");
  const auto &event = eventAt(collected, 1);
  REQUIRE(event.id == "7");
  REQUIRE(event.data == "x");
}

TEST_CASE("keeps the last event id across events", "[sse]") {
  const auto collected = feed({"id: 1\ndata: a\n\ndata: b\n\n"});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 2);
  REQUIRE(eventAt(collected, 0).id == "1");
  REQUIRE(eventAt(collected, 1).id == "1");
}

TEST_CASE("drops events without data unless asked", "[sse]") {
  REQUIRE(feed({"event: ping\n\n"}).parsed.empty());
  Options options;
  options.dispatchEmptyNamedEvents = true;
  const auto collected = feed({"event: ping\n\n"}, options);
  REQUIRE(collected.parsed.size() == 1);
  const auto &event = eventAt(collected, 0);
  REQUIRE(event.event == "ping");
  REQUIRE(event.data.empty());
}

TEST_CASE("strips a leading BOM", "[sse]") {
  const auto collected = feed({"\xEF\xBB\xBF" "data: x\n\n"});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 1);
  REQUIRE(eventAt(collected, 0).data == "x");
}

TEST_CASE("fails when the pending event exceeds the maximum size", "[sse]") {
  Options options;
  options.maxEventSize = 10;
  const auto collected = feed({"data: " + std::string(100, 'x')}, options);
  REQUIRE(collected.error.has_value());
  REQUIRE(collected.error->maxEventSize == 10);
  REQUIRE(collected.error->message().find("10") != std::string::npos);
  REQUIRE(collected.parsed.empty());
}

TEST_CASE("ignores an id containing NUL", "[sse]") {
  const std::string chunk("id: a\0b\ndata: x\n\n", 18);
  const auto collected = feed({chunk});
  REQUIRE(!collected.error);
  REQUIRE(collected.parsed.size() == 1);
  REQUIRE(!eventAt(collected, 0).id.has_value());
}
