#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <sys/stat.h>

#include "platform/file_ops.hpp"
#include "schema/environment_local.hpp"
#include "util/stream.hpp"
#include "util/uuid.hpp"
#include "../support/awaitable.hpp"

using namespace lazycode::schema::environment;
using lazycode::Result;

namespace {

constexpr double MAX_SAFE = 9007199254740991.0;

std::vector<std::uint8_t> bytes(std::string_view value) {
  std::vector<std::uint8_t> out;
  out.reserve(value.size());
  for (const char c : value) out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(c)));
  return out;
}

std::string text(const std::vector<std::uint8_t> &value) {
  return std::string(reinterpret_cast<const char *>(value.data()), value.size());
}

struct TempDir {
  std::filesystem::path path;

  TempDir() {
    const auto temp = std::filesystem::temp_directory_path() /
                      ("lazycode-local-environment-" + lazycode::util::uuid());
    std::filesystem::create_directories(temp);
    path = std::filesystem::canonical(temp);
  }
  ~TempDir() {
    std::error_code ignored;
    std::filesystem::remove_all(path, ignored);
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;

  std::string str() const { return path.string(); }
};

std::vector<std::string> directoryNames(const std::filesystem::path &directory) {
  std::vector<std::string> names;
  std::error_code ignored;
  for (const auto &entry : std::filesystem::directory_iterator(directory, ignored)) {
    names.push_back(entry.path().filename().string());
  }
  std::sort(names.begin(), names.end());
  return names;
}

void writeTextFile(const std::filesystem::path &path, std::string_view value) {
  std::ofstream out(path);
  out << value;
}

std::string readTextFile(const std::filesystem::path &path) {
  std::ifstream in(path);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool hasEntry(const std::vector<DirEntry> &entries, std::string_view name, FileType type) {
  for (const auto &entry : entries) {
    if (entry.name == name && entry.type == type) return true;
  }
  return false;
}

std::string causeMessage(const Failed &failed) { return failed.cause.value("message", std::string{}); }

}  // namespace

TEST_CASE("clamps oversized range lengths and past-EOF offsets on non-empty and empty files", "[environment-local]") {
  TempDir temp;
  const std::string target = temp.str() + "/sample.txt";
  const std::string empty = temp.str() + "/empty.txt";
  REQUIRE(runAwaitable(localFiles().write(target, bytes("0123456789"))));
  REQUIRE(runAwaitable(localFiles().write(empty, {})));

  const auto clamped = runAwaitable(localFiles().read(target, ReadRange{4, MAX_SAFE}));
  REQUIRE(clamped);
  CHECK(text(clamped.value().bytes) == "456789");
  CHECK(clamped.value().info.size == 10);

  const auto pastEnd = runAwaitable(localFiles().read(target, ReadRange{MAX_SAFE, MAX_SAFE}));
  REQUIRE(pastEnd);
  CHECK(pastEnd.value().bytes.empty());
  CHECK(pastEnd.value().info.size == 10);

  const auto emptyFromZero = runAwaitable(localFiles().read(empty, ReadRange{0, MAX_SAFE}));
  REQUIRE(emptyFromZero);
  CHECK(emptyFromZero.value().bytes.empty());
  CHECK(emptyFromZero.value().info.size == 0);

  const auto emptyPastEnd = runAwaitable(localFiles().read(empty, ReadRange{MAX_SAFE, MAX_SAFE}));
  REQUIRE(emptyPastEnd);
  CHECK(emptyPastEnd.value().bytes.empty());
  CHECK(emptyPastEnd.value().info.size == 0);
}

TEST_CASE("rejects negative and non-integer read ranges with Failed", "[environment-local]") {
  TempDir temp;
  const std::string target = temp.str() + "/sample.txt";
  REQUIRE(runAwaitable(localFiles().write(target, bytes("hello"))));

  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  const std::vector<ReadRange> ranges = {
      ReadRange{-1, 4}, ReadRange{0, -1}, ReadRange{nan, 4}, ReadRange{0, inf}, ReadRange{1.5, 1},
  };
  for (const auto &range : ranges) {
    const auto result = runAwaitable(localFiles().read(target, range));
    REQUIRE_FALSE(result);
    REQUIRE(std::holds_alternative<Failed>(result.error()));
    CHECK(causeMessage(std::get<Failed>(result.error())) == "Invalid read range");
  }
}

TEST_CASE("strips setuid, setgid and sticky bits from a replaced file while keeping its permissions",
          "[environment-local]") {
  TempDir temp;
  const std::string target = temp.str() + "/script.sh";
  REQUIRE(runAwaitable(localFiles().write(target, bytes("old"))));
  REQUIRE(::chmod(target.c_str(), 07755) == 0);
  const auto before = lazycode::platform::file_ops::statDetailed(target, false);
  REQUIRE(before.ok);
  CHECK((before.mode & 07000) == 07000);

  auto chunks = lazycode::util::fromArray<std::vector<std::uint8_t>, FileError>({bytes("new")});
  REQUIRE(runAwaitable(localFiles().writeStream(target, std::move(chunks))));

  const auto after = lazycode::platform::file_ops::statDetailed(target, false);
  REQUIRE(after.ok);
  CHECK((after.mode & 0777) == 0755);
  CHECK((after.mode & 07000) == 0);
  CHECK(readTextFile(target) == "new");
}

TEST_CASE("removes the staged copy when the write cannot replace its target", "[environment-local]") {
  TempDir temp;
  const std::string target = temp.str() + "/taken";
  REQUIRE(runAwaitable(localFiles().mkdir(target)));

  auto chunks = lazycode::util::fromArray<std::vector<std::uint8_t>, FileError>({bytes("data")});
  const auto result = runAwaitable(localFiles().writeStream(target, std::move(chunks)));
  REQUIRE_FALSE(result);
  REQUIRE(std::holds_alternative<Failed>(result.error()));
  CHECK(directoryNames(temp.path) == std::vector<std::string>{"taken"});
}

TEST_CASE("removes a staged copy whose handle cannot be closed", "[environment-local]") {
  TempDir temp;
  const std::string staged = temp.str() + "/.opencode-copy-test.tmp";
  writeTextFile(staged, "staged");
  const auto closing = [] { throw std::runtime_error("I/O error"); };

  runAwaitable(closeStagedFile(closing, staged, false));
  CHECK(directoryNames(temp.path).empty());

  writeTextFile(staged, "moved");
  runAwaitable(closeStagedFile(closing, staged, true));
  CHECK(directoryNames(temp.path) == std::vector<std::string>{".opencode-copy-test.tmp"});
}

TEST_CASE("reads zero-size procfs pseudo-files with a byte range", "[environment-local]") {
  const auto full = runAwaitable(localFiles().read("/proc/version", ReadRange{0, 256.0 * 1024.0}));
  REQUIRE(full);
  CHECK(full.value().info.size == 0);
  CHECK_FALSE(full.value().bytes.empty());
  CHECK(text(full.value().bytes).starts_with("Linux "));

  const auto prefix = runAwaitable(localFiles().read("/proc/version", ReadRange{0, 5}));
  REQUIRE(prefix);
  CHECK(text(prefix.value().bytes) == "Linux");
}

TEST_CASE("localFiles streams, resolves real paths and moves into directories", "[environment-local]") {
  TempDir temp;
  const std::string root = temp.str();
  const std::string target = root + "/stream.txt";
  REQUIRE(runAwaitable(localFiles().write(target, bytes("abcdef"))));

  const auto collected = runAwaitable(lazycode::util::runCollect(
      localFiles().stream(target, StreamOptions{1, 4})));
  REQUIRE(collected);
  std::vector<std::uint8_t> joined;
  for (const auto &chunk : collected.value()) joined.insert(joined.end(), chunk.begin(), chunk.end());
  CHECK(text(joined) == "bcde");

  const auto empty = runAwaitable(lazycode::util::runCollect(
      localFiles().stream(target, StreamOptions{0, 0})));
  REQUIRE(empty);
  CHECK(empty.value().empty());

  const std::string link = root + "/link.txt";
  lazycode::platform::file_ops::HostError linkError;
  REQUIRE(lazycode::platform::file_ops::symlinkPath(target, link, linkError));
  const auto resolved = runAwaitable(localFiles().realpath(link));
  REQUIRE(resolved);
  CHECK(resolved.value() == target);

  const std::string directory = root + "/destination";
  REQUIRE(runAwaitable(localFiles().mkdir(directory)));
  REQUIRE(runAwaitable(localFiles().move(target, directory)));
  const auto moved = runAwaitable(localFiles().read(directory + "/stream.txt", std::nullopt));
  REQUIRE(moved);
  CHECK(text(moved.value().bytes) == "abcdef");
  const auto missing = runAwaitable(localFiles().stat(target));
  REQUIRE_FALSE(missing);
  CHECK(std::holds_alternative<NotFound>(missing.error()));

  const std::string appended = root + "/append.txt";
  REQUIRE(runAwaitable(localFiles().append(appended, bytes("abc"))));
  REQUIRE(runAwaitable(localFiles().append(appended, bytes("def"))));
  const auto appendedRead = runAwaitable(localFiles().read(appended, std::nullopt));
  REQUIRE(appendedRead);
  CHECK(text(appendedRead.value().bytes) == "abcdef");

  const auto list = runAwaitable(localFiles().list(root));
  REQUIRE(list);
  CHECK(hasEntry(list.value(), "append.txt", FileType::file));
  CHECK(hasEntry(list.value(), "destination", FileType::directory));
  CHECK(hasEntry(list.value(), "link.txt", FileType::symlink));

  const auto wrongKind = runAwaitable(localFiles().list(target));
  REQUIRE_FALSE(wrongKind);
  REQUIRE(std::holds_alternative<NotFound>(wrongKind.error()));
}

TEST_CASE("local environment conformance", "[environment-local]") {
  Files files = localFiles();

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    const std::string target = root + "/hello.txt";
    REQUIRE(runAwaitable(files.write(target, bytes("hello"))));
    const auto result = runAwaitable(files.read(target, std::nullopt));
    REQUIRE(result);
    CHECK(text(result.value().bytes) == "hello");
    CHECK(result.value().info.type == FileType::file);
    CHECK(result.value().info.size == 5);
    const auto stat = runAwaitable(files.stat(target));
    REQUIRE(stat);
    CHECK(stat.value().type == result.value().info.type);
    CHECK(stat.value().size == result.value().info.size);
    CHECK(stat.value().mtimeMs == result.value().info.mtimeMs);
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    const std::string target = root + "/deferred.txt";
    const std::string source = root + "/source.txt";
    const std::string destination = root + "/destination.txt";
    REQUIRE(runAwaitable(files.mkdir(root)));
    auto read = files.read(target, std::nullopt);
    auto stat = files.stat(target);
    auto list = files.list(root);
    auto move = files.move(source, destination);

    REQUIRE(runAwaitable(files.write(target, bytes("first"))));
    REQUIRE(runAwaitable(files.write(source, bytes("moved"))));
    const auto first = runAwaitable(std::move(read));
    REQUIRE(first);
    CHECK(text(first.value().bytes) == "first");
    const auto status = runAwaitable(std::move(stat));
    REQUIRE(status);
    CHECK(status.value().size == 5);
    const auto entries = runAwaitable(std::move(list));
    REQUIRE(entries);
    CHECK(hasEntry(entries.value(), "deferred.txt", FileType::file));
    REQUIRE(runAwaitable(std::move(move)));
    const auto moved = runAwaitable(files.read(destination, std::nullopt));
    REQUIRE(moved);
    CHECK(text(moved.value().bytes) == "moved");

    REQUIRE(runAwaitable(files.write(target, bytes("second"))));
    const auto second = runAwaitable(files.read(target, std::nullopt));
    REQUIRE(second);
    CHECK(text(second.value().bytes) == "second");
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    const std::string missing = root + "/missing";
    const auto read = runAwaitable(files.read(missing, std::nullopt));
    REQUIRE_FALSE(read);
    CHECK(std::holds_alternative<NotFound>(read.error()));
    const auto stat = runAwaitable(files.stat(missing));
    REQUIRE_FALSE(stat);
    CHECK(std::holds_alternative<NotFound>(stat.error()));
    const auto list = runAwaitable(files.list(missing));
    REQUIRE_FALSE(list);
    CHECK(std::holds_alternative<NotFound>(list.error()));
    const auto move = runAwaitable(files.move(missing, root + "/other"));
    REQUIRE_FALSE(move);
    CHECK(std::holds_alternative<NotFound>(move.error()));
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    const std::string directory = root + "/directory";
    const std::string file = root + "/file";
    REQUIRE(runAwaitable(files.mkdir(directory)));
    REQUIRE(runAwaitable(files.write(file, bytes("data"))));
    const auto readError = runAwaitable(files.read(directory, std::nullopt));
    REQUIRE_FALSE(readError);
    REQUIRE(std::holds_alternative<WrongKind>(readError.error()));
    CHECK(std::get<WrongKind>(readError.error()).actual == FileType::directory);
    const auto listError = runAwaitable(files.list(file));
    REQUIRE_FALSE(listError);
    REQUIRE(std::holds_alternative<WrongKind>(listError.error()));
    CHECK(std::get<WrongKind>(listError.error()).actual == FileType::file);
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    const std::string target = root + "/one/two/file";
    REQUIRE(runAwaitable(files.write(target, bytes("nested"))));
    REQUIRE(runAwaitable(files.write(root + "/empty", {})));
    const auto parent = runAwaitable(files.stat(root + "/one/two"));
    REQUIRE(parent);
    CHECK(parent.value().type == FileType::directory);
    const auto empty = runAwaitable(files.stat(root + "/empty"));
    REQUIRE(empty);
    CHECK(empty.value().type == FileType::file);
    CHECK(empty.value().size == 0);
    const auto content = runAwaitable(files.read(target, std::nullopt));
    REQUIRE(content);
    CHECK(text(content.value().bytes) == "nested");
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    const std::string target = root + "/range";
    REQUIRE(runAwaitable(files.write(target, bytes("0123456789"))));
    const auto middle = runAwaitable(files.read(target, ReadRange{2, 4}));
    REQUIRE(middle);
    CHECK(text(middle.value().bytes) == "2345");
    const auto tail = runAwaitable(files.read(target, ReadRange{8, 8}));
    REQUIRE(tail);
    CHECK(text(tail.value().bytes) == "89");
    const auto beyond = runAwaitable(files.read(target, ReadRange{20, 4}));
    REQUIRE(beyond);
    CHECK(beyond.value().bytes.empty());
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    REQUIRE(runAwaitable(files.write(root + "/file name", bytes("data"))));
    REQUIRE(runAwaitable(files.mkdir(root + "/directory")));
    REQUIRE(runAwaitable(files.write(root + "/directory/nested", bytes("nested"))));
    const auto listed = runAwaitable(files.list(root));
    REQUIRE(listed);
    std::vector<DirEntry> sorted = listed.value();
    std::sort(sorted.begin(), sorted.end(),
              [](const DirEntry &left, const DirEntry &right) { return left.name < right.name; });
    REQUIRE(sorted.size() == 2);
    CHECK(sorted[0].name == "directory");
    CHECK(sorted[0].type == FileType::directory);
    CHECK(sorted[1].name == "file name");
    CHECK(sorted[1].type == FileType::file);
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    auto symlink = [](const std::string &target, const std::string &link) {
      lazycode::platform::file_ops::HostError error;
      REQUIRE(lazycode::platform::file_ops::symlinkPath(target, link, error));
    };
    REQUIRE(runAwaitable(files.write(root + "/target", bytes("target"))));
    REQUIRE(runAwaitable(files.write(root + "/target-dir/file", bytes("through link"))));
    symlink("../target", root + "/target-dir/entry-link");
    symlink("target", root + "/link");
    symlink("target-dir", root + "/link-dir");
    symlink("missing", root + "/dangling-link");

    const auto linkStat = runAwaitable(files.stat(root + "/link"));
    REQUIRE(linkStat);
    CHECK(linkStat.value().type == FileType::symlink);
    const auto rootEntries = runAwaitable(files.list(root));
    REQUIRE(rootEntries);
    CHECK(hasEntry(rootEntries.value(), "link", FileType::symlink));
    const auto throughLink = runAwaitable(files.read(root + "/link-dir/file", std::nullopt));
    REQUIRE(throughLink);
    CHECK(text(throughLink.value().bytes) == "through link");
    const auto directory = runAwaitable(files.list(root + "/link-dir"));
    REQUIRE(directory);
    REQUIRE(directory.value().size() == 2);
    CHECK(hasEntry(directory.value(), "entry-link", FileType::symlink));
    CHECK(hasEntry(directory.value(), "file", FileType::file));

    const auto fileError = runAwaitable(files.list(root + "/link"));
    REQUIRE_FALSE(fileError);
    REQUIRE(std::holds_alternative<WrongKind>(fileError.error()));
    CHECK(std::get<WrongKind>(fileError.error()).actual == FileType::file);
    const auto danglingError = runAwaitable(files.list(root + "/dangling-link"));
    REQUIRE_FALSE(danglingError);
    CHECK(std::holds_alternative<NotFound>(danglingError.error()));
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    auto symlink = [](const std::string &target, const std::string &link) {
      lazycode::platform::file_ops::HostError error;
      REQUIRE(lazycode::platform::file_ops::symlinkPath(target, link, error));
    };
    REQUIRE(runAwaitable(files.write(root + "/target", bytes("target content"))));
    REQUIRE(runAwaitable(files.mkdir(root + "/directory")));
    symlink("target", root + "/file-link");
    symlink("directory", root + "/directory-link");
    symlink("missing", root + "/dangling-link");

    const auto result = runAwaitable(files.read(root + "/file-link", std::nullopt));
    REQUIRE(result);
    CHECK(text(result.value().bytes) == "target content");
    CHECK(result.value().info.type == FileType::file);
    CHECK(result.value().info.size == static_cast<double>(std::string("target content").size()));
    const auto directoryError = runAwaitable(files.read(root + "/directory-link", std::nullopt));
    REQUIRE_FALSE(directoryError);
    REQUIRE(std::holds_alternative<WrongKind>(directoryError.error()));
    CHECK(std::get<WrongKind>(directoryError.error()).actual == FileType::directory);
    const auto danglingError = runAwaitable(files.read(root + "/dangling-link", std::nullopt));
    REQUIRE_FALSE(danglingError);
    CHECK(std::holds_alternative<NotFound>(danglingError.error()));
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    const std::string target = root + "/bytes.txt";
    REQUIRE(runAwaitable(files.append(target, bytes("abc"))));
    REQUIRE(runAwaitable(files.append(target, bytes("def"))));
    const auto result = runAwaitable(files.read(target, std::nullopt));
    REQUIRE(result);
    CHECK(text(result.value().bytes) == "abcdef");
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runAwaitable(files.mkdir(root)));
    const std::string source = root + "/source/file";
    const std::string destination = root + "/destination";
    REQUIRE(runAwaitable(files.write(source, bytes("moved"))));
    REQUIRE(runAwaitable(files.move(source, destination)));
    const auto moved = runAwaitable(files.read(destination, std::nullopt));
    REQUIRE(moved);
    CHECK(text(moved.value().bytes) == "moved");
    const auto sourceStat = runAwaitable(files.stat(source));
    REQUIRE_FALSE(sourceStat);
    CHECK(std::holds_alternative<NotFound>(sourceStat.error()));
    REQUIRE(runAwaitable(files.remove(root + "/source")));
    REQUIRE(runAwaitable(files.remove(root + "/source")));
    const auto removed = runAwaitable(files.stat(root + "/source"));
    REQUIRE_FALSE(removed);
    CHECK(std::holds_alternative<NotFound>(removed.error()));
  }
}
