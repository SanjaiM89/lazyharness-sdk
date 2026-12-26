#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "simulation/recording.hpp"
#include "util/base64.hpp"

namespace {

using namespace lazycode::simulation::recording;

namespace fs = std::filesystem;

struct TempDir {
  fs::path path;

  TempDir() {
    const auto base = fs::temp_directory_path();
    const auto unique = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(rand());
    path = base / ("lazycode-recording-" + unique);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

std::vector<std::string> readLines(const fs::path &path) {
  std::ifstream input(path);
  std::vector<std::string> lines;
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty()) lines.push_back(line);
  }
  return lines;
}

lazycode::schema::Json parse(const std::string &line) { return lazycode::schema::Json::parse(line); }

}  // namespace

TEST_CASE("streams ANSI chunks into a versioned JSONL timeline", "[simulation][recording]") {
  TempDir directory;
  const fs::path path = directory.path / "nested" / "timeline.jsonl";

  double now = 100;
  auto created = Timeline::create(path.string(), 80, 24, [&now] { return now; });
  REQUIRE(created.hasValue());
  auto timeline = std::move(created.value());

  CHECK(timeline->isTTY());
  CHECK(timeline->colorDepth() == 24);
  CHECK(timeline->columns() == 80);
  CHECK(timeline->rows() == 24);
  timeline->write("\x1b[2Jhello");
  now = 105;
  timeline->resize(100, 30);
  now = 110;
  const auto finished = timeline->finish();
  REQUIRE(finished.hasValue());
  CHECK(finished.value() == path.string());
  timeline->write("ignored");

  const auto lines = readLines(path);
  REQUIRE(lines.size() == 4);
  CHECK(parse(lines[0]) == lazycode::schema::Json{{"type", "header"},
                                                  {"version", 1},
                                                  {"cols", 80},
                                                  {"rows", 24},
                                                  {"encoding", "base64"}});
  const auto output = parse(lines[1]);
  CHECK(output.at("type") == "output");
  CHECK(output.at("at_ms") == 0);
  const auto decoded = lazycode::util::base64ToBytes(output.at("data").get<std::string>());
  CHECK(std::string(decoded.begin(), decoded.end()) == "\x1b[2Jhello");
  const auto resize = parse(lines[2]);
  CHECK(resize.at("type") == "resize");
  CHECK(resize.at("at_ms") == 5);
  CHECK(resize.at("cols") == 100);
  CHECK(resize.at("rows") == 30);
  const auto last = parse(lines[3]);
  CHECK(last.at("type") == "output");
  CHECK(last.at("data") == "");
  CHECK(last.at("at_ms") == 10);
}

TEST_CASE("finishes the pointer sidecar on the output clock without changing the v1 timeline",
          "[simulation][recording]") {
  TempDir directory;
  const fs::path path = directory.path / "timeline.jsonl";
  double now = 200;
  auto created = Timeline::create(path.string(), 80, 24, [&now] { return now; });
  REQUIRE(created.hasValue());
  auto timeline = std::move(created.value());
  timeline->write("before");
  now = 203;
  timeline->pointer(PointerAction::move, 12, 5);
  timeline->pointer(PointerAction::click, 15, 6);
  now = 204;
  timeline->write("after");
  now = 210;
  const auto first = timeline->finish();
  const auto second = timeline->finish();
  REQUIRE(first.hasValue());
  REQUIRE(second.hasValue());
  CHECK(first.value() == path.string());
  CHECK(second.value() == first.value());
  timeline->pointer(PointerAction::move, 30, 10);

  const auto pointerLines = readLines(directory.path / "timeline.pointers.jsonl");
  REQUIRE(pointerLines.size() == 2);
  std::vector<Pointer> pointers;
  for (const auto &line : pointerLines) pointers.push_back(decodePointer(parse(line)));
  CHECK(pointers[0].action == PointerAction::move);
  CHECK(pointers[0].x == 12);
  CHECK(pointers[0].y == 5);
  CHECK(pointers[1].action == PointerAction::click);
  CHECK(pointers[1].x == 15);
  CHECK(pointers[1].y == 6);

  const auto outputLines = readLines(path);
  REQUIRE(outputLines.size() == 4);
  const auto firstOutput = decodeEvent(parse(outputLines[1]));
  const auto lastOutput = decodeEvent(parse(outputLines.back()));
  REQUIRE(std::holds_alternative<Output>(firstOutput));
  REQUIRE(std::holds_alternative<Output>(lastOutput));
  CHECK(pointers[0].at_ms >= std::get<Output>(firstOutput).at_ms);
  CHECK(pointers[1].at_ms <= std::get<Output>(lastOutput).at_ms);
  for (const auto &line : outputLines) {
    const auto event = parse(line);
    const auto type = event.at("type").get<std::string>();
    CHECK((type == "header" || type == "output" || type == "resize"));
  }
}

TEST_CASE("joins both recording streams after an early pointer failure", "[simulation][recording]") {
  TempDir directory;
  const fs::path path = directory.path / "timeline.jsonl";
  double now = 300;
  auto created = Timeline::create(path.string(), 80, 24, [&now] { return now; });
  REQUIRE(created.hasValue());
  auto timeline = std::move(created.value());
  // A directory at the sidecar path makes the pointer stream fail to open.
  fs::create_directories(directory.path / "timeline.pointers.jsonl");
  timeline->pointer(PointerAction::move, 10, 5);
  timeline->pointer(PointerAction::move, 99, 99);
  const auto finishResult = timeline->finish();
  REQUIRE_FALSE(finishResult.hasValue());
  const auto second = timeline->finish();
  REQUIRE_FALSE(second.hasValue());
  CHECK(second.error() == finishResult.error());
}

TEST_CASE("encodes and decodes recording events and pointers", "[simulation][recording]") {
  TempDir directory;
  const fs::path path = directory.path / "no-suffix";
  auto created = Timeline::create(path.string(), 10, 5);
  REQUIRE(created.hasValue());
  auto timeline = std::move(created.value());
  timeline->pointer(PointerAction::scroll, 1.5, 2);
  CHECK(timeline->finish().hasValue());
  CHECK(pointerPath("a/b.jsonl") == "a/b.pointers.jsonl");
  CHECK(pointerPath("a/b") == "a/b.pointers.jsonl");

  const auto pointer = decodePointer(parse(readLines(directory.path / "no-suffix.pointers.jsonl")[0]));
  CHECK(pointer.action == PointerAction::scroll);
  CHECK(pointer.x == 1.5);
  CHECK(pointer.y == 2);
  CHECK(parse(encodePointer(pointer).dump()) == parse(readLines(directory.path / "no-suffix.pointers.jsonl")[0]));

  const auto header = decodeHeader(parse(encodeHeader(Header{10, 5}).dump()));
  CHECK(header == Header{10, 5});
  CHECK_THROWS(decodeEvent(parse(R"({"type":"bogus"})")));
  CHECK_THROWS(decodePointer(parse(R"({"atMs":1,"action":"bogus","x":0,"y":0})")));
}
