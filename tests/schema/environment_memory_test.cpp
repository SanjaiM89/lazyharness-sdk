#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "schema/environment_memory.hpp"
#include "../support/awaitable.hpp"

using namespace lazycode::schema::environment;
using lazycode::Result;
using lazycode::schema::Json;

namespace {

std::vector<std::uint8_t> bytes(std::string_view value) {
  std::vector<std::uint8_t> out;
  out.reserve(value.size());
  for (const char c : value) out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(c)));
  return out;
}

std::string text(const std::vector<std::uint8_t> &value) {
  return std::string(reinterpret_cast<const char *>(value.data()), value.size());
}

bool hasEntry(const std::vector<DirEntry> &entries, std::string_view name, FileType type) {
  for (const auto &entry : entries) {
    if (entry.name == name && entry.type == type) return true;
  }
  return false;
}

std::string causeMessage(const Failed &failed) { return failed.cause.value("message", std::string{}); }

std::string causeMessage(const FileError &error) { return causeMessage(std::get<Failed>(error)); }

}  // namespace

TEST_CASE("writes, stats, and reads a file with its info", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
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

TEST_CASE("observes filesystem state when an operation executes", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
  REQUIRE(runAwaitable(files.mkdir(root)));

  const std::string target = root + "/deferred.txt";
  const std::string source = root + "/source.txt";
  const std::string destination = root + "/destination.txt";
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

TEST_CASE("reports missing paths", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
  REQUIRE(runAwaitable(files.mkdir(root)));
  const std::string target = root + "/missing";

  const auto read = runAwaitable(files.read(target, std::nullopt));
  REQUIRE_FALSE(read);
  CHECK(std::holds_alternative<NotFound>(read.error()));
  const auto stat = runAwaitable(files.stat(target));
  REQUIRE_FALSE(stat);
  CHECK(std::holds_alternative<NotFound>(stat.error()));
  const auto list = runAwaitable(files.list(target));
  REQUIRE_FALSE(list);
  CHECK(std::holds_alternative<NotFound>(list.error()));
  const auto move = runAwaitable(files.move(target, root + "/other"));
  REQUIRE_FALSE(move);
  CHECK(std::holds_alternative<NotFound>(move.error()));
}

TEST_CASE("reports the actual kind", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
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

TEST_CASE("write creates parent directories", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
  REQUIRE(runAwaitable(files.mkdir(root)));
  const std::string target = root + "/one/two/file";
  REQUIRE(runAwaitable(files.write(target, bytes("nested"))));
  REQUIRE(runAwaitable(files.write(root + "/empty", std::vector<std::uint8_t>{})));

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

TEST_CASE("reads byte ranges", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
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

TEST_CASE("lists immediate entries with their kinds", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
  REQUIRE(runAwaitable(files.mkdir(root)));
  REQUIRE(runAwaitable(files.write(root + "/file name", bytes("data"))));
  REQUIRE(runAwaitable(files.mkdir(root + "/directory")));
  REQUIRE(runAwaitable(files.write(root + "/directory/nested", bytes("nested"))));

  const auto listed = runAwaitable(files.list(root));
  REQUIRE(listed);
  REQUIRE(listed.value().size() == 2);
  CHECK(listed.value()[0].name == "directory");
  CHECK(listed.value()[0].type == FileType::directory);
  CHECK(listed.value()[1].name == "file name");
  CHECK(listed.value()[1].type == FileType::file);
}

TEST_CASE("preserves symlink metadata while following symlinks for content", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
  REQUIRE(runAwaitable(files.mkdir(root)));
  REQUIRE(runAwaitable(files.write(root + "/target", bytes("target"))));
  REQUIRE(runAwaitable(files.write(root + "/target-dir/file", bytes("through link"))));
  REQUIRE(runAwaitable(driver.symlink("../target", root + "/target-dir/entry-link")));
  REQUIRE(runAwaitable(driver.symlink("target", root + "/link")));
  REQUIRE(runAwaitable(driver.symlink("target-dir", root + "/link-dir")));
  REQUIRE(runAwaitable(driver.symlink("missing", root + "/dangling-link")));

  const auto linkStat = runAwaitable(files.stat(root + "/link"));
  REQUIRE(linkStat);
  CHECK(linkStat.value().type == FileType::symlink);
  CHECK(linkStat.value().size == 6);
  const auto rootEntries = runAwaitable(files.list(root));
  REQUIRE(rootEntries);
  CHECK(hasEntry(rootEntries.value(), "link", FileType::symlink));
  const auto throughLink = runAwaitable(files.read(root + "/link-dir/file", std::nullopt));
  REQUIRE(throughLink);
  CHECK(text(throughLink.value().bytes) == "through link");
  const auto directory = runAwaitable(files.list(root + "/link-dir"));
  REQUIRE(directory);
  REQUIRE(directory.value().size() == 2);
  CHECK(directory.value()[0].name == "entry-link");
  CHECK(directory.value()[0].type == FileType::symlink);
  CHECK(directory.value()[1].name == "file");
  CHECK(directory.value()[1].type == FileType::file);

  const auto fileError = runAwaitable(files.list(root + "/link"));
  REQUIRE_FALSE(fileError);
  REQUIRE(std::holds_alternative<WrongKind>(fileError.error()));
  CHECK(std::get<WrongKind>(fileError.error()).actual == FileType::file);
  const auto danglingError = runAwaitable(files.list(root + "/dangling-link"));
  REQUIRE_FALSE(danglingError);
  CHECK(std::holds_alternative<NotFound>(danglingError.error()));
}

TEST_CASE("follows symlinks when reading", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
  REQUIRE(runAwaitable(files.mkdir(root)));
  REQUIRE(runAwaitable(files.write(root + "/target", bytes("target content"))));
  REQUIRE(runAwaitable(files.mkdir(root + "/directory")));
  REQUIRE(runAwaitable(driver.symlink("target", root + "/file-link")));
  REQUIRE(runAwaitable(driver.symlink("directory", root + "/directory-link")));
  REQUIRE(runAwaitable(driver.symlink("missing", root + "/dangling-link")));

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

TEST_CASE("appends to a file, creating it when missing", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
  REQUIRE(runAwaitable(files.mkdir(root)));
  const std::string target = root + "/bytes.txt";
  REQUIRE(runAwaitable(files.append(target, bytes("abc"))));
  REQUIRE(runAwaitable(files.append(target, bytes("def"))));
  const auto result = runAwaitable(files.read(target, std::nullopt));
  REQUIRE(result);
  CHECK(text(result.value().bytes) == "abcdef");
}

TEST_CASE("moves files and removes trees idempotently", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string root = "/workspace";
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

TEST_CASE("rejects negative and non-integer read ranges with Failed", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  const std::string target = "/sample.txt";
  REQUIRE(runAwaitable(files.write(target, bytes("hello"))));

  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  const std::vector<ReadRange> ranges = {
      ReadRange{-1, 4}, ReadRange{0, -1}, ReadRange{nan, 4}, ReadRange{0, inf},
      ReadRange{1.5, 1}, ReadRange{0, 9007199254740992.0},
  };
  for (const auto &range : ranges) {
    const auto result = runAwaitable(files.read(target, range));
    REQUIRE_FALSE(result);
    REQUIRE(std::holds_alternative<Failed>(result.error()));
    const auto &failure = std::get<Failed>(result.error());
    CHECK(failure.path == target);
    CHECK(causeMessage(result.error()) == "Invalid read range");
  }
}

TEST_CASE("preserves root on remove('/') while deleting children and refuses move('/')", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  REQUIRE(runAwaitable(files.write("/dir/nested.txt", bytes("hi"))));
  REQUIRE(runAwaitable(files.write("/top.txt", bytes("yo"))));

  REQUIRE(runAwaitable(files.remove("/")));
  const auto root = runAwaitable(files.stat("/"));
  REQUIRE(root);
  CHECK(root.value().type == FileType::directory);
  const auto listed = runAwaitable(files.list("/"));
  REQUIRE(listed);
  CHECK(listed.value().empty());
  const auto top = runAwaitable(files.stat("/top.txt"));
  REQUIRE_FALSE(top);
  CHECK(std::holds_alternative<NotFound>(top.error()));
  const auto nested = runAwaitable(files.stat("/dir/nested.txt"));
  REQUIRE_FALSE(nested);
  CHECK(std::holds_alternative<NotFound>(nested.error()));

  const auto moved = runAwaitable(files.move("/", "/elsewhere"));
  REQUIRE_FALSE(moved);
  REQUIRE(std::holds_alternative<Failed>(moved.error()));
  CHECK(std::get<Failed>(moved.error()).path == "/");
  CHECK(causeMessage(moved.error()) == "Cannot move root directory");
}

TEST_CASE("follows memory symlinks with typeFollowing and resolves loops as missing", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  REQUIRE(runAwaitable(files.mkdir("/directory")));
  REQUIRE(runAwaitable(files.write("/file", std::vector<std::uint8_t>{})));
  REQUIRE(runAwaitable(driver.symlink("/directory", "/directory-link")));
  REQUIRE(runAwaitable(driver.symlink("/file", "/file-link")));
  REQUIRE(runAwaitable(driver.symlink("/missing", "/dangling-link")));

  const auto directory = runAwaitable(typeFollowing(files, "/directory-link"));
  REQUIRE(directory);
  CHECK(directory.value() == FileType::directory);
  const auto file = runAwaitable(typeFollowing(files, "/file-link"));
  REQUIRE(file);
  CHECK(file.value() == FileType::file);
  const auto dangling = runAwaitable(typeFollowing(files, "/dangling-link"));
  REQUIRE_FALSE(dangling);
  CHECK(std::holds_alternative<NotFound>(dangling.error()));

  REQUIRE(runAwaitable(driver.symlink("/loop-b", "/loop-a")));
  REQUIRE(runAwaitable(driver.symlink("/loop-a", "/loop-b")));
  const auto loopRead = runAwaitable(files.read("/loop-a", std::nullopt));
  REQUIRE_FALSE(loopRead);
  CHECK(std::holds_alternative<NotFound>(loopRead.error()));
  const auto loopWrite = runAwaitable(files.write("/loop-a", bytes("never")));
  REQUIRE_FALSE(loopWrite);
  REQUIRE(std::holds_alternative<Failed>(loopWrite.error()));
  CHECK(causeMessage(loopWrite.error()) == "Cannot resolve symlink: /loop-a");
}

TEST_CASE("moves directory trees and applies directory destination rules", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  REQUIRE(runAwaitable(files.write("/from/a.txt", bytes("a"))));
  REQUIRE(runAwaitable(files.write("/from/nested/b.txt", bytes("b"))));
  REQUIRE(runAwaitable(files.mkdir("/existing")));

  REQUIRE(runAwaitable(files.move("/from", "/existing")));
  const auto a = runAwaitable(files.read("/existing/from/a.txt", std::nullopt));
  REQUIRE(a);
  CHECK(text(a.value().bytes) == "a");
  const auto b = runAwaitable(files.read("/existing/from/nested/b.txt", std::nullopt));
  REQUIRE(b);
  CHECK(text(b.value().bytes) == "b");
  const auto old = runAwaitable(files.stat("/from"));
  REQUIRE_FALSE(old);
  CHECK(std::holds_alternative<NotFound>(old.error()));

  REQUIRE(runAwaitable(files.mkdir("/outer/inner")));
  const auto intoSelf = runAwaitable(files.move("/outer", "/outer/inner"));
  REQUIRE_FALSE(intoSelf);
  REQUIRE(std::holds_alternative<Failed>(intoSelf.error()));
  CHECK(causeMessage(intoSelf.error()) == "Cannot move a directory into itself: /outer");

  REQUIRE(runAwaitable(files.write("/taken", bytes("file"))));
  REQUIRE(runAwaitable(files.mkdir("/source-dir")));
  const auto overwrite = runAwaitable(files.move("/source-dir", "/taken"));
  REQUIRE_FALSE(overwrite);
  REQUIRE(std::holds_alternative<Failed>(overwrite.error()));
  CHECK(causeMessage(overwrite.error()) == "Cannot overwrite a non-directory with a directory: /taken");
}

TEST_CASE("reports memory mkdir, write, append, and symlink failures", "[environment-memory]") {
  MemoryDriver driver;
  Files files = driver.files();
  REQUIRE(runAwaitable(files.write("/parent/file", bytes("x"))));

  const auto mkdirOverFile = runAwaitable(files.mkdir("/parent/file"));
  REQUIRE_FALSE(mkdirOverFile);
  REQUIRE(std::holds_alternative<Failed>(mkdirOverFile.error()));
  CHECK(causeMessage(mkdirOverFile.error()) == "Path is not a directory: /parent/file");

  const auto mkdirUnderFile = runAwaitable(files.mkdir("/parent/file/child"));
  REQUIRE_FALSE(mkdirUnderFile);
  REQUIRE(std::holds_alternative<Failed>(mkdirUnderFile.error()));
  CHECK(causeMessage(mkdirUnderFile.error()) == "Path is not a directory: /parent/file");

  const auto writeParentFile = runAwaitable(files.write("/parent/file/child.txt", bytes("x")));
  REQUIRE_FALSE(writeParentFile);
  REQUIRE(std::holds_alternative<Failed>(writeParentFile.error()));
  CHECK(causeMessage(writeParentFile.error()) == "Path is not a directory: /parent/file");

  const auto writeDirectory = runAwaitable(files.write("/parent", bytes("x")));
  REQUIRE_FALSE(writeDirectory);
  REQUIRE(std::holds_alternative<Failed>(writeDirectory.error()));
  CHECK(causeMessage(writeDirectory.error()) == "Path is a directory: /parent");

  const auto appendDirectory = runAwaitable(files.append("/parent", bytes("x")));
  REQUIRE_FALSE(appendDirectory);
  REQUIRE(std::holds_alternative<Failed>(appendDirectory.error()));
  CHECK(causeMessage(appendDirectory.error()) == "Path is not a file: /parent");

  const auto appendMissingParent = runAwaitable(files.append("/missing-dir/file", bytes("x")));
  REQUIRE_FALSE(appendMissingParent);
  REQUIRE(std::holds_alternative<Failed>(appendMissingParent.error()));
  CHECK(causeMessage(appendMissingParent.error()) == "Parent directory does not exist: /missing-dir");

  const auto symlinkMissingParent = runAwaitable(driver.symlink("target", "/missing-dir/link"));
  REQUIRE_FALSE(symlinkMissingParent);
  REQUIRE(std::holds_alternative<Failed>(symlinkMissingParent.error()));
  CHECK(causeMessage(symlinkMissingParent.error()) == "Parent directory does not exist: /missing-dir");

  const auto symlinkParentFile = runAwaitable(driver.symlink("target", "/parent/file/link"));
  REQUIRE_FALSE(symlinkParentFile);
  REQUIRE(std::holds_alternative<Failed>(symlinkParentFile.error()));
  CHECK(causeMessage(symlinkParentFile.error()) == "Parent is not a directory: /parent/file");
}

TEST_CASE("memory driver refuses processes with a typed PlatformError", "[environment-memory]") {
  MemoryDriver driver;
  const auto standard = driver.spawn(MemoryCommand{true, "echo"});
  CHECK(standard.tag == "PlatformError");
  CHECK(standard.module == "EnvironmentMemory");
  CHECK(standard.method == "spawn");
  CHECK(standard.pathOrDescriptor == "echo");
  CHECK(standard.cause.path == "echo");
  CHECK(causeMessage(standard.cause) == "The memory driver cannot spawn processes");
  CHECK(standard.message() == "spawn echo");

  const auto pipeline = driver.spawn(MemoryCommand{false, "ignored"});
  CHECK(pipeline.pathOrDescriptor == "pipeline");
  CHECK(pipeline.cause.path == "pipeline");
}
