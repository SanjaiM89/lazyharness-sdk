#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "platform/spawner.hpp"
#include "schema/environment_exec_defaults.hpp"
#include "schema/environment_memory.hpp"
#include "util/media.hpp"
#include "util/uuid.hpp"
#include "../support/awaitable.hpp"

using namespace lazycode::schema::environment;
using lazycode::Result;
using lazycode::platform::ChildProcess;
using lazycode::platform::Command;
using lazycode::platform::LinuxSpawner;
using lazycode::platform::Spawner;
using lazycode::util::media::PathFlavor;

namespace {

namespace fs = std::filesystem;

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
  fs::path path;

  TempDir() {
    const auto temp = fs::temp_directory_path() / ("lazycode-exec-environment-" + lazycode::util::uuid());
    fs::create_directories(temp);
    path = fs::canonical(temp);
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;

  std::string str() const { return path.string(); }
};

std::string readTextFile(const fs::path &path) {
  std::ifstream input(path);
  return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void writeTextFile(const fs::path &path, std::string_view value) {
  std::ofstream output(path);
  output << value;
}

std::vector<std::string> directoryNames(const fs::path &directory) {
  std::vector<std::string> names;
  std::error_code ignored;
  for (const auto &entry : fs::directory_iterator(directory, ignored)) {
    names.push_back(entry.path().filename().string());
  }
  std::sort(names.begin(), names.end());
  return names;
}

int fileMode(const fs::path &path) {
  struct stat info {};
  if (::stat(path.c_str(), &info) != 0) return -1;
  return static_cast<int>(info.st_mode);
}

bool hasEntry(const std::vector<DirEntry> &entries, std::string_view name, FileType type) {
  for (const auto &entry : entries) {
    if (entry.name == name && entry.type == type) return true;
  }
  return false;
}

// Runs an awaitable on a context without waiting for unrelated work such as a
// live child's reaper, so spawnToFile can return while the child is running.
template <class T>
T runLazy(asio::io_context &context, asio::awaitable<T> work) {
  struct State {
    std::exception_ptr error;
    std::optional<T> value;
    bool done = false;
  };
  auto state = std::make_shared<State>();
  asio::co_spawn(
      context, std::move(work),
      [state](std::exception_ptr error, T value) {
        state->error = error;
        state->value.emplace(std::move(value));
        state->done = true;
      });
  context.restart();
  while (!state->done) context.run_one();
  if (state->error) std::rethrow_exception(state->error);
  return std::move(*state->value);
}

SpawnToFileInput spawnInput(const std::string &command, std::vector<std::string> args, const std::string &cwd,
                            std::map<std::string, std::string> env, const std::string &outputFile) {
  SpawnToFileInput input;
  input.command = command;
  input.args = std::move(args);
  input.cwd = cwd;
  input.env = std::move(env);
  input.outputFile = outputFile;
  return input;
}

asio::awaitable<Result<FileRead, FileError>> overrideRead(std::string, std::optional<ReadRange>) {
  co_return Result<FileRead, FileError>::ok(FileRead{FileInfo{FileType::file, 8, 0}, bytes("override")});
}

asio::awaitable<Result<std::string, FileError>> overrideRealpath(std::string path) {
  co_return Result<std::string, FileError>::ok("custom:" + path);
}

class FailingSpawner final : public Spawner {
 public:
  int spawns = 0;

  asio::awaitable<Result<std::shared_ptr<ChildProcess>, std::string>> spawn(const Command &) override {
    ++spawns;
    co_return Result<std::shared_ptr<ChildProcess>, std::string>::err("spawn should not be called");
  }
};

}  // namespace

TEST_CASE("writes merged output to a 0600 file, creating parent directories and passing the env",
          "[environment-exec]") {
  TempDir temp;
  const std::string outputFile = temp.str() + "/new dir/sh big.out";

  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  auto spawnToFile = execSpawnToFile(spawner, PathFlavor(false));
  auto started = runLazy(context, spawnToFile(spawnInput(
                              "sh", {"-c", "printf 'out:%s\\n' \"$GREETING\"; printf 'err\\n' >&2; exit 3"},
                              temp.str(), {{"GREETING", "hi"}}, outputFile)));
  REQUIRE(started);
  auto proc = std::move(started).value();
  CHECK(proc.pid > 0);

  auto exit = runLazy(context, proc.exit());
  REQUIRE(exit);
  REQUIRE(exit.value().code.has_value());
  CHECK(exit.value().code.value() == 3);
  CHECK(readTextFile(outputFile) == "out:hi\nerr\n");
  CHECK((fileMode(outputFile) & 0777) == 0600);
  CHECK((fileMode(temp.path / "new dir") & 0777) == 0700);
}

TEST_CASE("refuses an output path that already exists, whether a file, a directory or a symlink",
          "[environment-exec]") {
  TempDir temp;
  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  auto spawnToFile = execSpawnToFile(spawner, PathFlavor(false));

  auto spawn = [&](const std::string &outputFile) {
    auto started = runLazy(context, spawnToFile(spawnInput("sh", {"-c", "echo never"}, temp.str(), {}, outputFile)));
    REQUIRE(started);
    return std::move(started).value();
  };

  const std::string existing = temp.str() + "/existing";
  writeTextFile(existing, "old");
  auto existingProc = spawn(existing);
  auto existingExit = runLazy(context, existingProc.exit());
  REQUIRE(existingExit);
  REQUIRE(existingExit.value().code.has_value());
  CHECK(existingExit.value().code.value() != 0);
  CHECK(readTextFile(existing) == "old");

  const std::string directory = temp.str() + "/taken";
  fs::create_directory(directory);
  auto directoryProc = spawn(directory);
  auto directoryExit = runLazy(context, directoryProc.exit());
  REQUIRE(directoryExit);
  REQUIRE(directoryExit.value().code.has_value());
  CHECK(directoryExit.value().code.value() != 0);
  REQUIRE(directoryExit.value().outputError.has_value());
  CHECK(std::regex_search(directoryExit.value().outputError.value(),
                          std::regex("overwrite|existing|directory", std::regex::icase)));
  CHECK(S_ISDIR(fileMode(directory)));

  const std::string victim = temp.str() + "/victim";
  const std::string link = temp.str() + "/link";
  writeTextFile(victim, "keep");
  REQUIRE(::symlink(victim.c_str(), link.c_str()) == 0);
  auto linkProc = spawn(link);
  auto linkExit = runLazy(context, linkProc.exit());
  REQUIRE(linkExit);
  REQUIRE(linkExit.value().code.has_value());
  CHECK(linkExit.value().code.value() != 0);
  CHECK(readTextFile(victim) == "keep");
}

TEST_CASE("refuses a command whose name starts with a dash, which exec would read as an option",
          "[environment-exec]") {
  TempDir temp;
  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  auto spawnToFile = execSpawnToFile(spawner, PathFlavor(false));

  auto error = runLazy(context, spawnToFile(spawnInput("-echo", {}, temp.str(), {}, temp.str() + "/dash.out")));
  REQUIRE_FALSE(error);
  CHECK(error.error().module == "Environment");
  CHECK(error.error().method == "spawnToFile");
  CHECK(error.error().message().find("starts with \"-\"") != std::string::npos);
  CHECK(error.error().description == "\"-echo\" is not a command: it starts with \"-\"");
  CHECK(directoryNames(temp.path).empty());
}

TEST_CASE("runs its wrapper under /bin/sh and, when present, /bin/dash", "[environment-exec]") {
  TempDir temp;
  std::vector<std::string> shells{"/bin/sh"};
  if (::access("/bin/dash", F_OK) == 0) shells.push_back("/bin/dash");
  const char *rawPath = ::getenv("PATH");
  const std::string inherited = rawPath == nullptr ? std::string() : std::string(rawPath);

  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  auto spawnToFile = execSpawnToFile(spawner, PathFlavor(false));

  for (const auto &shell : shells) {
    const std::string name = fs::path(shell).filename().string();
    const fs::path bin = temp.path / name;
    fs::create_directories(bin);
    fs::create_symlink(shell, bin / "sh");
    const std::string outputFile = (temp.path / (name + ".out")).string();
    auto started = runLazy(context, spawnToFile(spawnInput(
                                "echo", {"wrapped"}, temp.str(), {{"PATH", bin.string() + ":" + inherited}},
                                outputFile)));
    REQUIRE(started);
    auto exit = runLazy(context, started.value().exit());
    REQUIRE(exit);
    REQUIRE(exit.value().code.has_value());
    CHECK(exit.value().code.value() == 0);
    CHECK(readTextFile(outputFile) == "wrapped\n");
  }
}

TEST_CASE("writes under a relative parent directory whose name starts with a dash", "[environment-exec]") {
  TempDir temp;
  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  auto spawnToFile = execSpawnToFile(spawner, PathFlavor(false));

  auto started =
      runLazy(context, spawnToFile(spawnInput("echo", {"dash"}, temp.str(), {}, "-deep/out.txt")));
  REQUIRE(started);
  auto exit = runLazy(context, started.value().exit());
  REQUIRE(exit);
  REQUIRE(exit.value().code.has_value());
  CHECK(exit.value().code.value() == 0);
  CHECK(readTextFile(temp.path / "-deep" / "out.txt") == "dash\n");
  CHECK((fileMode(temp.path / "-deep") & 0777) == 0700);
}

TEST_CASE("reports a signal kill instead of an exit code", "[environment-exec]") {
  TempDir temp;
  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  auto spawnToFile = execSpawnToFile(spawner, PathFlavor(false));

  auto started =
      runLazy(context, spawnToFile(spawnInput("sh", {"-c", "sleep 30"}, temp.str(), {}, temp.str() + "/sig.out")));
  REQUIRE(started);
  auto proc = std::move(started).value();

  asio::co_spawn(
      context,
      [&context, &proc]() -> asio::awaitable<void> {
        asio::steady_timer timer(context);
        timer.expires_after(std::chrono::milliseconds(50));
        co_await timer.async_wait(asio::use_awaitable);
        proc.kill("SIGKILL");
      },
      asio::detached);

  auto exit = runLazy(context, proc.exit());
  REQUIRE(exit);
  CHECK_FALSE(exit.value().code.has_value());
  REQUIRE(exit.value().signal.has_value());
  CHECK(exit.value().signal.value() == "SIGKILL");
}

TEST_CASE("makeFiles skips exec defaults for complete overrides and merges partial overrides",
          "[environment-exec]") {
  MemoryDriver memory;
  Files complete = memory.files();
  CHECK(isCompleteFiles(complete));
  CHECK_FALSE(isCompleteFiles(Files{}));

  auto failing = std::make_shared<FailingSpawner>();
  Files files = makeFiles(Driver{failing, complete});
  REQUIRE(runAwaitable(files.mkdir("/workspace/makefiles")));
  REQUIRE(runAwaitable(files.write("/workspace/makefiles/a.txt", bytes("ok"))));
  const auto read = runAwaitable(files.read("/workspace/makefiles/a.txt", std::nullopt));
  REQUIRE(read);
  CHECK(text(read.value().bytes) == "ok");
  CHECK(failing->spawns == 0);

  TempDir temp;
  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  Files overrides;
  overrides.read = overrideRead;
  overrides.realpath = overrideRealpath;
  CHECK_FALSE(isCompleteFiles(overrides));

  Files merged = makeFiles(spawner, overrides);
  const std::string root = temp.str();
  auto written = runLazy(context, merged.write(root + "/real.txt", bytes("fallback")));
  REQUIRE(written);
  auto stat = runLazy(context, merged.stat(root + "/real.txt"));
  REQUIRE(stat);
  CHECK(stat.value().type == FileType::file);
  CHECK(stat.value().size == 8);
  auto listed = runLazy(context, merged.list(root));
  REQUIRE(listed);
  CHECK(hasEntry(listed.value(), "real.txt", FileType::file));
  auto overridden = runLazy(context, merged.read(root + "/does-not-exist", std::nullopt));
  REQUIRE(overridden);
  CHECK(text(overridden.value().bytes) == "override");
  auto resolved = runLazy(context, merged.realpath("/x"));
  REQUIRE(resolved);
  CHECK(resolved.value() == "custom:/x");
}

TEST_CASE("GNU exec environment conformance", "[environment-exec]") {
  asio::io_context context;
  auto spawner = std::make_shared<LinuxSpawner>(context.get_executor());
  Files files = execDefaults(spawner);

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    const std::string target = root + "/hello.txt";
    REQUIRE(runLazy(context, files.write(target, bytes("hello"))));
    const auto result = runLazy(context, files.read(target, std::nullopt));
    REQUIRE(result);
    CHECK(text(result.value().bytes) == "hello");
    CHECK(result.value().info.type == FileType::file);
    CHECK(result.value().info.size == 5);
    const auto stat = runLazy(context, files.stat(target));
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
    REQUIRE(runLazy(context, files.mkdir(root)));
    auto read = files.read(target, std::nullopt);
    auto stat = files.stat(target);
    auto list = files.list(root);
    auto move = files.move(source, destination);

    REQUIRE(runLazy(context, files.write(target, bytes("first"))));
    REQUIRE(runLazy(context, files.write(source, bytes("moved"))));
    const auto first = runLazy(context, std::move(read));
    REQUIRE(first);
    CHECK(text(first.value().bytes) == "first");
    const auto status = runLazy(context, std::move(stat));
    REQUIRE(status);
    CHECK(status.value().size == 5);
    const auto entries = runLazy(context, std::move(list));
    REQUIRE(entries);
    CHECK(hasEntry(entries.value(), "deferred.txt", FileType::file));
    REQUIRE(runLazy(context, std::move(move)));
    const auto moved = runLazy(context, files.read(destination, std::nullopt));
    REQUIRE(moved);
    CHECK(text(moved.value().bytes) == "moved");

    REQUIRE(runLazy(context, files.write(target, bytes("second"))));
    const auto second = runLazy(context, files.read(target, std::nullopt));
    REQUIRE(second);
    CHECK(text(second.value().bytes) == "second");
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    const std::string missing = root + "/missing";
    const auto read = runLazy(context, files.read(missing, std::nullopt));
    REQUIRE_FALSE(read);
    CHECK(std::holds_alternative<NotFound>(read.error()));
    const auto stat = runLazy(context, files.stat(missing));
    REQUIRE_FALSE(stat);
    CHECK(std::holds_alternative<NotFound>(stat.error()));
    const auto list = runLazy(context, files.list(missing));
    REQUIRE_FALSE(list);
    CHECK(std::holds_alternative<NotFound>(list.error()));
    const auto move = runLazy(context, files.move(missing, root + "/other"));
    REQUIRE_FALSE(move);
    CHECK(std::holds_alternative<NotFound>(move.error()));
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    const std::string directory = root + "/directory";
    const std::string file = root + "/file";
    REQUIRE(runLazy(context, files.mkdir(directory)));
    REQUIRE(runLazy(context, files.write(file, bytes("data"))));
    const auto readError = runLazy(context, files.read(directory, std::nullopt));
    REQUIRE_FALSE(readError);
    REQUIRE(std::holds_alternative<WrongKind>(readError.error()));
    CHECK(std::get<WrongKind>(readError.error()).actual == FileType::directory);
    const auto listError = runLazy(context, files.list(file));
    REQUIRE_FALSE(listError);
    REQUIRE(std::holds_alternative<WrongKind>(listError.error()));
    CHECK(std::get<WrongKind>(listError.error()).actual == FileType::file);
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    const std::string target = root + "/one/two/file";
    REQUIRE(runLazy(context, files.write(target, bytes("nested"))));
    REQUIRE(runLazy(context, files.write(root + "/empty", {})));
    const auto parent = runLazy(context, files.stat(root + "/one/two"));
    REQUIRE(parent);
    CHECK(parent.value().type == FileType::directory);
    const auto empty = runLazy(context, files.stat(root + "/empty"));
    REQUIRE(empty);
    CHECK(empty.value().type == FileType::file);
    CHECK(empty.value().size == 0);
    const auto content = runLazy(context, files.read(target, std::nullopt));
    REQUIRE(content);
    CHECK(text(content.value().bytes) == "nested");
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    const std::string target = root + "/range";
    REQUIRE(runLazy(context, files.write(target, bytes("0123456789"))));
    const auto middle = runLazy(context, files.read(target, ReadRange{2, 4}));
    REQUIRE(middle);
    CHECK(text(middle.value().bytes) == "2345");
    const auto tail = runLazy(context, files.read(target, ReadRange{8, 8}));
    REQUIRE(tail);
    CHECK(text(tail.value().bytes) == "89");
    const auto beyond = runLazy(context, files.read(target, ReadRange{20, 4}));
    REQUIRE(beyond);
    CHECK(beyond.value().bytes.empty());
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    REQUIRE(runLazy(context, files.write(root + "/file name", bytes("data"))));
    REQUIRE(runLazy(context, files.mkdir(root + "/directory")));
    REQUIRE(runLazy(context, files.write(root + "/directory/nested", bytes("nested"))));
    const auto listed = runLazy(context, files.list(root));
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
    REQUIRE(runLazy(context, files.mkdir(root)));
    auto symlink = [](const std::string &target, const std::string &link) {
      fs::create_symlink(target, link);
    };
    REQUIRE(runLazy(context, files.write(root + "/target", bytes("target"))));
    REQUIRE(runLazy(context, files.write(root + "/target-dir/file", bytes("through link"))));
    symlink("../target", root + "/target-dir/entry-link");
    symlink("target", root + "/link");
    symlink("target-dir", root + "/link-dir");
    symlink("missing", root + "/dangling-link");

    const auto linkStat = runLazy(context, files.stat(root + "/link"));
    REQUIRE(linkStat);
    CHECK(linkStat.value().type == FileType::symlink);
    const auto rootEntries = runLazy(context, files.list(root));
    REQUIRE(rootEntries);
    CHECK(hasEntry(rootEntries.value(), "link", FileType::symlink));
    const auto throughLink = runLazy(context, files.read(root + "/link-dir/file", std::nullopt));
    REQUIRE(throughLink);
    CHECK(text(throughLink.value().bytes) == "through link");
    const auto directory = runLazy(context, files.list(root + "/link-dir"));
    REQUIRE(directory);
    REQUIRE(directory.value().size() == 2);
    CHECK(hasEntry(directory.value(), "entry-link", FileType::symlink));
    CHECK(hasEntry(directory.value(), "file", FileType::file));

    const auto fileError = runLazy(context, files.list(root + "/link"));
    REQUIRE_FALSE(fileError);
    REQUIRE(std::holds_alternative<WrongKind>(fileError.error()));
    CHECK(std::get<WrongKind>(fileError.error()).actual == FileType::file);
    const auto danglingError = runLazy(context, files.list(root + "/dangling-link"));
    REQUIRE_FALSE(danglingError);
    CHECK(std::holds_alternative<NotFound>(danglingError.error()));
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    auto symlink = [](const std::string &target, const std::string &link) {
      fs::create_symlink(target, link);
    };
    REQUIRE(runLazy(context, files.write(root + "/target", bytes("target content"))));
    REQUIRE(runLazy(context, files.mkdir(root + "/directory")));
    symlink("target", root + "/file-link");
    symlink("directory", root + "/directory-link");
    symlink("missing", root + "/dangling-link");

    const auto result = runLazy(context, files.read(root + "/file-link", std::nullopt));
    REQUIRE(result);
    CHECK(text(result.value().bytes) == "target content");
    CHECK(result.value().info.type == FileType::file);
    CHECK(result.value().info.size == static_cast<double>(std::string("target content").size()));
    const auto directoryError = runLazy(context, files.read(root + "/directory-link", std::nullopt));
    REQUIRE_FALSE(directoryError);
    REQUIRE(std::holds_alternative<WrongKind>(directoryError.error()));
    CHECK(std::get<WrongKind>(directoryError.error()).actual == FileType::directory);
    const auto danglingError = runLazy(context, files.read(root + "/dangling-link", std::nullopt));
    REQUIRE_FALSE(danglingError);
    CHECK(std::holds_alternative<NotFound>(danglingError.error()));
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    const std::string target = root + "/bytes.txt";
    REQUIRE(runLazy(context, files.append(target, bytes("abc"))));
    REQUIRE(runLazy(context, files.append(target, bytes("def"))));
    const auto result = runLazy(context, files.read(target, std::nullopt));
    REQUIRE(result);
    CHECK(text(result.value().bytes) == "abcdef");
  }

  {
    TempDir temp;
    const std::string root = temp.str();
    REQUIRE(runLazy(context, files.mkdir(root)));
    const std::string source = root + "/source/file";
    const std::string destination = root + "/destination";
    REQUIRE(runLazy(context, files.write(source, bytes("moved"))));
    REQUIRE(runLazy(context, files.move(source, destination)));
    const auto moved = runLazy(context, files.read(destination, std::nullopt));
    REQUIRE(moved);
    CHECK(text(moved.value().bytes) == "moved");
    const auto sourceStat = runLazy(context, files.stat(source));
    REQUIRE_FALSE(sourceStat);
    CHECK(std::holds_alternative<NotFound>(sourceStat.error()));
    REQUIRE(runLazy(context, files.remove(root + "/source")));
    REQUIRE(runLazy(context, files.remove(root + "/source")));
    const auto removed = runLazy(context, files.stat(root + "/source"));
    REQUIRE_FALSE(removed);
    CHECK(std::holds_alternative<NotFound>(removed.error()));
  }
}
