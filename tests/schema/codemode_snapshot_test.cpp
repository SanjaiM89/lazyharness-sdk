#include <catch2/catch_test_macros.hpp>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "platform/file_ops.hpp"
#include "schema/codemode_snapshot_file.hpp"
#include "schema/codemode_snapshots.hpp"

using namespace lazycode::schema;
namespace cs = lazycode::schema::codemode_snapshots;
namespace csf = lazycode::schema::codemode_snapshot_file;
namespace fs = std::filesystem;
namespace io = lazycode::platform::file_ops;

namespace {

constexpr int64_t DAY_MS = 24ll * 60 * 60 * 1000;

struct TempDir {
  fs::path path;

  TempDir() {
    std::string pattern = (fs::temp_directory_path() / "lazycode-codemode-snapshot-XXXXXX").string();
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const char *created = ::mkdtemp(buffer.data());
    REQUIRE(created != nullptr);
    path = created;
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;
  ~TempDir() {
    std::error_code error;
    fs::remove_all(path, error);
  }
};

struct Fixture {
  TempDir tmp;
  std::string cache;
  std::string root;
  cs::Interface store;

  explicit Fixture(std::function<int64_t()> now = {})
      : cache((tmp.path / "cache").string()),
        root((fs::path(cache) / csf::DIRECTORY).string()),
        store(csf::fileStore(cache, std::move(now))) {}
};

cs::Header makeHeader(const std::string &runID) {
  Json state = Json::object();
  state["steps"] = Json::array({Json{{"key", "call_1"}, {"status", "completed"}}});
  state["rows"] = Json{{"call_1", Json{{"attempts", 1}}}};
  state["diffs"] = Json{{"src/app.ts", "baseline"}};
  return cs::Header{"build-fingerprint", runID, "ses_test", state, std::nullopt};
}

std::string snapshotPath(const std::string &root, const std::string &runID) {
  return (fs::path(root) / (runID + ".snapshot")).string();
}

bool exists(const std::string &file) {
  std::error_code error;
  return fs::exists(file, error) && !error;
}

std::vector<uint8_t> readBytes(const std::string &file) {
  std::ifstream input(file, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void writeBytes(const std::string &file, const std::vector<uint8_t> &bytes) {
  std::ofstream output(file, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void setMtime(const std::string &file, int64_t millis) {
  struct timespec times[2];
  times[0].tv_sec = static_cast<time_t>(millis / 1000);
  times[0].tv_nsec = static_cast<long>((millis % 1000) * 1000000);
  times[1] = times[0];
  REQUIRE(::utimensat(AT_FDCWD, file.c_str(), times, 0) == 0);
}

int modeOf(const std::string &file) {
  struct stat info {};
  REQUIRE(::stat(file.c_str(), &info) == 0);
  return static_cast<int>(info.st_mode & 0777);
}

std::vector<uint8_t> rawSnapshot(const std::vector<uint8_t> &json, const std::vector<uint8_t> &bytes = {1}) {
  std::vector<uint8_t> content;
  for (const char c : csf::MAGIC) content.push_back(static_cast<uint8_t>(c));
  content.push_back(csf::VERSION);
  const uint32_t length = static_cast<uint32_t>(json.size());
  content.push_back(static_cast<uint8_t>(length & 0xFF));
  content.push_back(static_cast<uint8_t>((length >> 8) & 0xFF));
  content.push_back(static_cast<uint8_t>((length >> 16) & 0xFF));
  content.push_back(static_cast<uint8_t>((length >> 24) & 0xFF));
  content.insert(content.end(), json.begin(), json.end());
  content.insert(content.end(), bytes.begin(), bytes.end());
  return content;
}

std::vector<uint8_t> toBytes(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

void requireOk(const cs::WriteResult &result) { REQUIRE(result.hasValue()); }

}  // namespace

TEST_CASE("round trips the header and the snapshot bytes", "[codemode-snapshot]") {
  Fixture fixture;
  const std::vector<uint8_t> bytes{0, 1, 2, 255};
  requireOk(fixture.store.write("run_round_trip", makeHeader("run_round_trip"), bytes));
  const auto found = fixture.store.read("run_round_trip");
  REQUIRE(found.has_value());
  REQUIRE(found->header == makeHeader("run_round_trip"));
  REQUIRE(found->bytes == bytes);
  REQUIRE(io::listNames(fixture.root) == std::vector<std::string>{"run_round_trip.snapshot"});
}

TEST_CASE("reads a missing file as none and removes a file without failing", "[codemode-snapshot]") {
  Fixture fixture;
  REQUIRE_FALSE(fixture.store.read("run_missing").has_value());
  fixture.store.remove("run_missing");

  requireOk(fixture.store.write("run_removed", makeHeader("run_removed"), {1}));
  fixture.store.remove("run_removed");
  REQUIRE_FALSE(fixture.store.read("run_removed").has_value());
  REQUIRE_FALSE(exists(snapshotPath(fixture.root, "run_removed")));
}

TEST_CASE("reads a truncated, foreign or newer file as none and deletes it", "[codemode-snapshot]") {
  Fixture fixture;
  const std::string file = snapshotPath(fixture.root, "run_bad");
  requireOk(fixture.store.write("run_bad", makeHeader("run_bad"), {1, 2, 3}));
  const std::vector<uint8_t> valid = readBytes(file);

  std::vector<std::vector<uint8_t>> cases;
  cases.emplace_back(valid.begin(), valid.begin() + 16);
  cases.emplace_back(valid.begin(), valid.begin() + static_cast<ptrdiff_t>(csf::MAGIC.size() + 9));
  {
    std::vector<uint8_t> flipped = valid;
    flipped[0] = static_cast<uint8_t>(flipped[0] + 1);
    cases.push_back(std::move(flipped));
  }
  {
    std::vector<uint8_t> newer = valid;
    newer[csf::MAGIC.size()] = static_cast<uint8_t>(csf::VERSION + 1);
    cases.push_back(std::move(newer));
  }
  for (const auto &bytes : cases) {
    requireOk(fixture.store.write("run_bad", makeHeader("run_bad"), {1, 2, 3}));
    writeBytes(file, bytes);
    REQUIRE_FALSE(fixture.store.read("run_bad").has_value());
    REQUIRE_FALSE(exists(file));
  }

  requireOk(fixture.store.write("run_bad", makeHeader("run_bad"), {1, 2, 3}));
  REQUIRE(::truncate(file.c_str(), static_cast<off_t>(csf::MAX_BYTES + 1)) == 0);
  REQUIRE_FALSE(fixture.store.read("run_bad").has_value());
  REQUIRE_FALSE(exists(file));
}

TEST_CASE("leaves no temporary or partial file when the write cannot replace its destination", "[codemode-snapshot]") {
  Fixture fixture;
  fs::create_directories(snapshotPath(fixture.root, "run_blocked"));
  const auto result = fixture.store.write("run_blocked", makeHeader("run_blocked"), {1, 2, 3});
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(std::holds_alternative<cs::WriteError>(result.error()));
  auto names = io::listNames(fixture.root);
  std::sort(names.begin(), names.end());
  REQUIRE(names == std::vector<std::string>{"run_blocked.snapshot"});
}

TEST_CASE("refuses a snapshot over the size cap without writing a file", "[codemode-snapshot]") {
  Fixture fixture;
  const std::vector<uint8_t> bytes(static_cast<size_t>(csf::MAX_BYTES + 1));
  const auto result = fixture.store.write("run_large", makeHeader("run_large"), bytes);
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(std::holds_alternative<cs::TooLargeError>(result.error()));
  const auto &error = std::get<cs::TooLargeError>(result.error());
  REQUIRE(error.size > static_cast<double>(csf::MAX_BYTES));
  REQUIRE(error.max == static_cast<double>(csf::MAX_BYTES));
  REQUIRE_FALSE(exists(snapshotPath(fixture.root, "run_large")));
}

TEST_CASE("sweeps unkept and expired files and only old temporary files", "[codemode-snapshot]") {
  Fixture fixture;
  for (const std::string runID : {"run_keep", "run_drop", "run_expired"}) {
    requireOk(fixture.store.write(runID, makeHeader(runID), {1}));
  }
  const int64_t now = io::nowMillis();
  const int64_t expired = now - 8 * DAY_MS;
  const int64_t oldTemporary = now - 2 * 60 * 60 * 1000;
  setMtime(snapshotPath(fixture.root, "run_drop"), oldTemporary);
  const std::string partial = (fs::path(fixture.root) / "run_partial.tmp").string();
  const std::string writing = (fs::path(fixture.root) / "run_writing.tmp").string();
  writeBytes(partial, toBytes("partial"));
  writeBytes(writing, toBytes("being written"));
  writeBytes((fs::path(fixture.root) / "notes.txt").string(), toBytes("not a snapshot"));
  setMtime(snapshotPath(fixture.root, "run_expired"), expired);
  setMtime(partial, oldTemporary);

  cs::SweepOptions options;
  options.keep = [] { return std::set<std::string>{"run_keep"}; };
  fixture.store.sweep(options);

  REQUIRE(exists(snapshotPath(fixture.root, "run_keep")));
  REQUIRE_FALSE(exists(snapshotPath(fixture.root, "run_drop")));
  REQUIRE_FALSE(exists(snapshotPath(fixture.root, "run_expired")));
  REQUIRE_FALSE(exists(partial));
  REQUIRE(exists(writing));
  REQUIRE(exists((fs::path(fixture.root) / "notes.txt").string()));
}

TEST_CASE("keeps its directory under the cache directory", "[codemode-snapshot]") {
  Fixture fixture;
  REQUIRE(fs::path(fixture.root).parent_path().filename() == "cache");
  requireOk(fixture.store.write("run_cache", makeHeader("run_cache"), {1}));
  REQUIRE(exists(snapshotPath(fixture.root, "run_cache")));
}

TEST_CASE("fails with a typed error when the directory cannot be created", "[codemode-snapshot]") {
  Fixture fixture;
  fs::create_directories(fs::path(fixture.root).parent_path());
  writeBytes(fixture.root, toBytes("a file where the directory belongs"));
  const auto result = fixture.store.write("run_nodir", makeHeader("run_nodir"), {1});
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(std::holds_alternative<cs::WriteError>(result.error()));
}

TEST_CASE("refuses unsafe run IDs on write, read and remove", "[codemode-snapshot]") {
  Fixture fixture;
  requireOk(fixture.store.write("run_safe", makeHeader("run_safe"), {1}));
  const std::vector<std::string> unsafe{"", ".", "..", "a/b", "a\\b", std::string("a\0b", 3)};
  for (const std::string &runID : unsafe) {
    const auto result = fixture.store.write(runID, makeHeader(runID), {1});
    REQUIRE_FALSE(result.hasValue());
    REQUIRE(std::holds_alternative<cs::WriteError>(result.error()));
    REQUIRE_FALSE(fixture.store.read(runID).has_value());
    fixture.store.remove(runID);
  }
  REQUIRE(io::listNames(fixture.root) == std::vector<std::string>{"run_safe.snapshot"});
}

TEST_CASE("overwrites a run ID's snapshot", "[codemode-snapshot]") {
  Fixture fixture;
  requireOk(fixture.store.write("run_over", makeHeader("run_over"), {1}));
  cs::Header updated = makeHeader("run_over");
  updated.fingerprint = "next";
  requireOk(fixture.store.write("run_over", updated, {2, 3}));
  const auto found = fixture.store.read("run_over");
  REQUIRE(found.has_value());
  REQUIRE(found->header.fingerprint == "next");
  REQUIRE(found->bytes == std::vector<uint8_t>{2, 3});
}

TEST_CASE("reads a header that is bad JSON, invalid, empty or not UTF-8 as none and deletes it",
          "[codemode-snapshot]") {
  Fixture fixture;
  const std::string file = snapshotPath(fixture.root, "run_header");
  const std::vector<uint8_t> valid = toBytes(encode(makeHeader("run_header")).dump());
  std::vector<uint8_t> invalidUtf8(valid.begin(), valid.begin() + 16);
  invalidUtf8.push_back(0xff);
  invalidUtf8.insert(invalidUtf8.end(), valid.begin() + 16, valid.end());

  const std::vector<std::vector<uint8_t>> cases{
      toBytes("{not json"),
      toBytes(Json{{"runID", "run_header"}}.dump()),
      std::vector<uint8_t>{},
      invalidUtf8,
  };
  for (const auto &json : cases) {
    requireOk(fixture.store.write("run_header", makeHeader("run_header"), {1}));
    writeBytes(file, rawSnapshot(json));
    REQUIRE_FALSE(fixture.store.read("run_header").has_value());
    REQUIRE_FALSE(exists(file));
  }
}

TEST_CASE("reads a snapshot whose header names another run as none and deletes it", "[codemode-snapshot]") {
  Fixture fixture;
  requireOk(fixture.store.write("run_a", makeHeader("run_a"), {1}));
  const std::vector<uint8_t> content = readBytes(snapshotPath(fixture.root, "run_a"));
  writeBytes(snapshotPath(fixture.root, "run_b"), content);
  REQUIRE_FALSE(fixture.store.read("run_b").has_value());
  REQUIRE_FALSE(exists(snapshotPath(fixture.root, "run_b")));
  REQUIRE(fixture.store.read("run_a").has_value());
}

TEST_CASE("keeps an unkept snapshot written within the grace window", "[codemode-snapshot]") {
  Fixture fixture;
  requireOk(fixture.store.write("run_fresh", makeHeader("run_fresh"), {1}));
  cs::SweepOptions options;
  options.keep = [] { return std::set<std::string>{}; };
  fixture.store.sweep(options);
  REQUIRE(exists(snapshotPath(fixture.root, "run_fresh")));
}

TEST_CASE("sweeps with a custom maxAge", "[codemode-snapshot]") {
  Fixture fixture;
  requireOk(fixture.store.write("run_hour", makeHeader("run_hour"), {1}));
  const int64_t old = io::nowMillis() - 2 * 60 * 60 * 1000;
  setMtime(snapshotPath(fixture.root, "run_hour"), old);

  cs::SweepOptions threeHours;
  threeHours.keep = [] { return std::set<std::string>{"run_hour"}; };
  threeHours.maxAge = 3.0 * 60 * 60 * 1000;
  fixture.store.sweep(threeHours);
  REQUIRE(exists(snapshotPath(fixture.root, "run_hour")));

  cs::SweepOptions oneHour;
  oneHour.keep = [] { return std::set<std::string>{"run_hour"}; };
  oneHour.maxAge = 1.0 * 60 * 60 * 1000;
  fixture.store.sweep(oneHour);
  REQUIRE_FALSE(exists(snapshotPath(fixture.root, "run_hour")));
}

TEST_CASE("does not evaluate keep when there is no snapshot or temporary file", "[codemode-snapshot]") {
  Fixture fixture;
  bool called = false;
  cs::SweepOptions options;
  options.keep = [&] {
    called = true;
    return std::set<std::string>{};
  };
  fixture.store.sweep(options);
  REQUIRE_FALSE(called);

  fs::create_directories(fixture.root);
  writeBytes((fs::path(fixture.root) / "notes.txt").string(), toBytes("not a snapshot"));
  fixture.store.sweep(options);
  REQUIRE_FALSE(called);
}

TEST_CASE("sweeps before the directory exists", "[codemode-snapshot]") {
  Fixture fixture;
  cs::SweepOptions options;
  options.keep = [] { return std::set<std::string>{}; };
  fixture.store.sweep(options);
  REQUIRE_FALSE(exists(fixture.root));
}

TEST_CASE("measures age by the Effect clock", "[codemode-snapshot]") {
  const int64_t future = io::nowMillis() + 8 * DAY_MS;
  Fixture fixture([future] { return future; });
  requireOk(fixture.store.write("run_clock", makeHeader("run_clock"), {1}));
  cs::SweepOptions options;
  options.keep = [] { return std::set<std::string>{"run_clock"}; };
  fixture.store.sweep(options);
  REQUIRE_FALSE(exists(snapshotPath(fixture.root, "run_clock")));
}

TEST_CASE("keeps a file it could not read", "[codemode-snapshot]") {
  Fixture fixture;
  const std::string target = (fs::path(fixture.root) / "target").string();
  fs::create_directories(target);
  const std::string link = snapshotPath(fixture.root, "run_unreadable");
  REQUIRE(::symlink(target.c_str(), link.c_str()) == 0);
  REQUIRE_FALSE(fixture.store.read("run_unreadable").has_value());
  struct stat info {};
  REQUIRE(::lstat(link.c_str(), &info) == 0);
}

TEST_CASE("reads an entry that is not a regular file as none without opening it", "[codemode-snapshot]") {
  Fixture fixture;
  fs::create_directories(fixture.root);
  const std::string fifo = snapshotPath(fixture.root, "run_fifo");
  REQUIRE(::mkfifo(fifo.c_str(), 0600) == 0);
  REQUIRE_FALSE(fixture.store.read("run_fifo").has_value());
  REQUIRE(exists(fifo));
}

TEST_CASE("keeps the snapshot directory and file private to the user", "[codemode-snapshot]") {
  Fixture fixture;
  requireOk(fixture.store.write("run_private", makeHeader("run_private"), {1}));
  REQUIRE(modeOf(fixture.root) == 0700);
  REQUIRE(modeOf(snapshotPath(fixture.root, "run_private")) == 0600);
}

TEST_CASE("CodeModeSnapshots header and errors round-trip JSON", "[codemode-snapshot]") {
  const cs::Header header = makeHeader("run_round");
  REQUIRE(decode<cs::Header>(encode(header)).value() == header);

  const cs::TooLargeError tooLarge{100, 64};
  REQUIRE(tooLarge.message() == "Code mode snapshot is 100 bytes, over the 64 byte limit");
  REQUIRE(decode<cs::TooLargeError>(encode(tooLarge)).value() == tooLarge);

  const cs::WriteError writeError{"run_x", cs::Defect{"Error", "disk full", std::nullopt}};
  REQUIRE(writeError.message() == "Could not save Code Mode snapshot \"run_x\"");
  REQUIRE(decode<cs::WriteError>(encode(writeError)).value() == writeError);

  cs::Header withRepl = header;
  withRepl.repl = true;
  REQUIRE(decode<cs::Header>(encode(withRepl)).value() == withRepl);
}
