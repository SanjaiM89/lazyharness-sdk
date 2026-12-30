#include "schema/environment_exec_defaults.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <signal.h>

#include <asio/experimental/awaitable_operators.hpp>

#include "schema/environment.hpp"
#include "schema/environment_files.hpp"

namespace lazycode::schema::environment {

std::string SpawnToFileError::message() const { return description; }

namespace {

using asio::experimental::awaitable_operators::operator&&;
using platform::ChildProcess;
using platform::Command;
using platform::ExitStatus;
using platform::Spawner;

constexpr int NOT_FOUND = 44;
constexpr int WRONG_KIND = 45;
constexpr int FAILED = 46;
constexpr char TAB = '\t';

Json errorCause(std::string message) {
  return Json{{"name", "Error"}, {"message", std::move(message)}};
}

Failed failed(const std::string &path, std::string message) {
  return Failed{path, errorCause(std::move(message)), std::nullopt};
}

std::string trim(std::string_view text) {
  const size_t begin = text.find_first_not_of(" \t\r\n\v\f");
  if (begin == std::string_view::npos) return {};
  const size_t end = text.find_last_not_of(" \t\r\n\v\f");
  return std::string(text.substr(begin, end - begin + 1));
}

std::vector<std::uint8_t> toBytes(std::string_view value) {
  std::vector<std::uint8_t> out;
  out.reserve(value.size());
  for (const char c : value) out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(c)));
  return out;
}

std::string signalName(int signal) {
  if (const char *abbrev = ::sigabbrev_np(signal)) return std::string("SIG") + abbrev;
  return "SIG" + std::to_string(signal);
}

int parseSignal(std::string_view name) {
  struct Entry {
    std::string_view name;
    int value;
  };
  const Entry entries[] = {
      {"SIGHUP", SIGHUP},       {"SIGINT", SIGINT},     {"SIGQUIT", SIGQUIT},   {"SIGILL", SIGILL},
      {"SIGTRAP", SIGTRAP},     {"SIGABRT", SIGABRT},   {"SIGBUS", SIGBUS},     {"SIGFPE", SIGFPE},
      {"SIGKILL", SIGKILL},     {"SIGUSR1", SIGUSR1},   {"SIGSEGV", SIGSEGV},   {"SIGUSR2", SIGUSR2},
      {"SIGPIPE", SIGPIPE},     {"SIGALRM", SIGALRM},   {"SIGTERM", SIGTERM},   {"SIGCHLD", SIGCHLD},
      {"SIGCONT", SIGCONT},     {"SIGSTOP", SIGSTOP},   {"SIGTSTP", SIGTSTP},   {"SIGTTIN", SIGTTIN},
      {"SIGTTOU", SIGTTOU},     {"SIGURG", SIGURG},     {"SIGXCPU", SIGXCPU},   {"SIGXFSZ", SIGXFSZ},
      {"SIGVTALRM", SIGVTALRM}, {"SIGPROF", SIGPROF},   {"SIGWINCH", SIGWINCH}, {"SIGIO", SIGIO},
      {"SIGPWR", SIGPWR},       {"SIGSYS", SIGSYS},
  };
  for (const auto &entry : entries) {
    if (entry.name == name) return entry.value;
  }
  return 0;
}

std::string formatNumber(double value) {
  if (std::isfinite(value) && std::floor(value) == value && std::abs(value) <= 9007199254740991.0) {
    return std::to_string(static_cast<long long>(value));
  }
  char buffer[64];
  const auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, value);
  if (error == std::errc()) return std::string(buffer, end);
  std::ostringstream out;
  out << value;
  return out.str();
}

double jsNumber(std::string_view raw) {
  const std::string value = trim(raw);
  if (value.empty()) return 0.0;
  char *end = nullptr;
  errno = 0;
  const double parsed = std::strtod(value.c_str(), &end);
  if (end == value.c_str() || *end != '\0') return std::numeric_limits<double>::quiet_NaN();
  return parsed;
}

FileType parseType(std::string_view value) {
  if (value == "regular file" || value == "regular empty file" || value == "f") return FileType::file;
  if (value == "directory" || value == "d") return FileType::directory;
  if (value == "symbolic link" || value == "l") return FileType::symlink;
  return FileType::other;
}

FileInfo parseInfo(std::string_view bytes) {
  const std::string value = trim(bytes);
  const size_t first = value.find(TAB);
  const size_t second = first == std::string::npos ? std::string::npos : value.find(TAB, first + 1);
  if (first == std::string::npos || second == std::string::npos) throw std::runtime_error("Invalid stat output");
  const size_t third = value.find(TAB, second + 1);
  const std::string rawType = value.substr(0, first);
  const std::string rawSize = value.substr(first + 1, second - first - 1);
  const std::string rawMtime =
      third == std::string::npos ? value.substr(second + 1) : value.substr(second + 1, third - second - 1);
  const double size = jsNumber(rawSize);
  const double mtimeMs = jsNumber(rawMtime) * 1000.0;
  if (rawType.empty() || !std::isfinite(size) || !std::isfinite(mtimeMs)) {
    throw std::runtime_error("Invalid stat output");
  }
  return FileInfo{parseType(rawType), size, mtimeMs};
}

std::vector<DirEntry> parseList(std::string_view bytes) {
  std::vector<std::string_view> fields;
  size_t start = 0;
  while (true) {
    const size_t end = bytes.find('\0', start);
    if (end == std::string_view::npos) {
      fields.push_back(bytes.substr(start));
      break;
    }
    fields.push_back(bytes.substr(start, end - start));
    start = end + 1;
  }
  fields.pop_back();
  if (fields.size() % 2 != 0) throw std::runtime_error("Invalid find output");
  std::vector<DirEntry> entries;
  entries.reserve(fields.size() / 2);
  for (size_t index = 0; index < fields.size(); index += 2) {
    entries.push_back(DirEntry{std::string(fields[index + 1]), parseType(fields[index])});
  }
  return entries;
}

std::string loadMetadata(std::string_view flags = {}) {
  const std::string flagPart = flags.empty() ? std::string() : " " + std::string(flags);
  return "\nmetadata=$(stat" + flagPart + " -c '%F" + std::string(1, TAB) + "%s" + std::string(1, TAB) +
         "%Y' -- \"$1\" 2>&1) || {\n"
         "  case \"$metadata\" in\n"
         "    *'No such file or directory'*|*'Not a directory'*) exit " +
         std::to_string(NOT_FOUND) +
         " ;;\n"
         "    *) printf '%s' \"$metadata\" >&2; exit " +
         std::to_string(FAILED) +
         " ;;\n"
         "  esac\n"
         "}\n";
}

std::string statScript() { return loadMetadata() + "printf '%s\\n' \"$metadata\"\n"; }

std::string readScript() {
  return loadMetadata("-L") + "kind=${metadata%%" + std::string(1, TAB) +
         "*}\n"
         "if [ \"$kind\" != 'regular file' ] && [ \"$kind\" != 'regular empty file' ]; then\n"
         "  printf '%s' \"$kind\" >&2\n"
         "  exit " +
         std::to_string(WRONG_KIND) +
         "\n"
         "fi\n"
         "printf '%s\\n' \"$metadata\"\n"
         "if [ \"$2\" = range ]; then\n"
         "  dd if=\"$1\" iflag=skip_bytes,count_bytes skip=\"$3\" count=\"$4\" status=none\n"
         "else\n"
         "  cat -- \"$1\"\n"
         "fi\n";
}

std::string listScript() {
  return loadMetadata("-L") + "kind=${metadata%%" + std::string(1, TAB) +
         "*}\n"
         "if [ \"$kind\" != directory ]; then\n"
         "  printf '%s' \"$kind\" >&2\n"
         "  exit " +
         std::to_string(WRONG_KIND) +
         "\n"
         "fi\n"
         "find -H \"$1\" -mindepth 1 -maxdepth 1 -printf '%y\\0%f\\0'\n";
}

std::string moveScript() { return loadMetadata() + "mv -- \"$1\" \"$2\"\n"; }

std::string spawnToFileScript() {
  return R"SH(
out=$1
shift
(umask 077 && command -p mkdir -p -- "$(command -p dirname -- "$out")") || exit 1
mask=$(umask); umask 077; set -C
exec >"$out" 2>&1
set +C; umask "$mask"
exec "$@"
)SH";
}

struct ExecResult {
  int exitCode = 0;
  std::string stdoutBytes;
  std::string stderrBytes;
};

struct CollectedOutput {
  std::string data;
  bool truncated = false;
};

asio::awaitable<Result<CollectedOutput, std::string>> collectOutput(std::shared_ptr<ChildProcess> child,
                                                                     bool fromStderr, size_t cap) {
  CollectedOutput out;
  size_t total = 0;
  while (true) {
    Result<std::string, std::string> chunk;
    if (fromStderr) {
      chunk = co_await child->readStderr();
    } else {
      chunk = co_await child->readStdout();
    }
    if (!chunk) co_return Result<CollectedOutput, std::string>::err(chunk.error());
    const std::string &data = chunk.value();
    if (data.empty()) break;
    const size_t remaining = total < cap ? cap - total : 0;
    if (remaining > 0) out.data.append(data.data(), std::min(remaining, data.size()));
    total += data.size();
    if (total > cap) out.truncated = true;
  }
  co_return Result<CollectedOutput, std::string>::ok(std::move(out));
}

asio::awaitable<Result<void, std::string>> feedStdin(std::shared_ptr<ChildProcess> child,
                                                     std::optional<std::vector<std::uint8_t>> input) {
  Result<void, std::string> result = Result<void, std::string>::ok();
  if (input) {
    const std::string_view view(reinterpret_cast<const char *>(input->data()), input->size());
    auto written = co_await child->writeStdin(view);
    if (!written) result = Result<void, std::string>::err(written.error());
  }
  child->closeStdin();
  co_return result;
}

asio::awaitable<ExitStatus> waitChild(std::shared_ptr<ChildProcess> child) { co_return co_await child->wait(); }

asio::awaitable<Result<void, std::string>> drainOutput(std::shared_ptr<ChildProcess> child) {
  while (true) {
    auto chunk = co_await child->readStdout();
    if (!chunk || chunk.value().empty()) co_return Result<void, std::string>::ok();
  }
}

asio::awaitable<Result<ExecResult, Failed>> runExec(std::shared_ptr<Spawner> spawner, std::string path,
                                                    std::string script, std::vector<std::string> args,
                                                    std::optional<std::vector<std::uint8_t>> stdinBytes) {
  using ResultType = Result<ExecResult, Failed>;
  if (!spawner) co_return ResultType::err(failed(path, "spawner is unavailable"));

  Command command;
  command.command = "sh";
  command.args = {"-c", std::move(script), "sh", path};
  for (auto &arg : args) command.args.push_back(std::move(arg));
  command.options.env = std::map<std::string, std::optional<std::string>>{{"LC_ALL", "C"}};
  command.options.extendEnv = true;

  auto spawned = co_await spawner->spawn(command);
  if (!spawned) co_return ResultType::err(failed(path, spawned.error()));
  auto child = spawned.value();

  auto all = co_await (collectOutput(child, false, EXEC_MAX_DATA_BYTES) &&
                       collectOutput(child, true, EXEC_MAX_ERROR_BYTES) && waitChild(child) &&
                       feedStdin(child, stdinBytes));
  auto &stdoutResult = std::get<0>(all);
  auto &stderrResult = std::get<1>(all);
  ExitStatus status = std::get<2>(all);
  auto &stdinResult = std::get<3>(all);

  if (!stdoutResult) co_return ResultType::err(failed(path, stdoutResult.error()));
  if (!stderrResult) co_return ResultType::err(failed(path, stderrResult.error()));
  if (!stdinResult) co_return ResultType::err(failed(path, stdinResult.error()));
  if (stdoutResult.value().truncated || stderrResult.value().truncated) {
    co_return ResultType::err(failed(path, "Process output exceeded its collection limit"));
  }
  if (status.signal) {
    co_return ResultType::err(failed(path, "Process exited with signal " + signalName(*status.signal)));
  }
  co_return ResultType::ok(ExecResult{status.code.value_or(0), std::move(stdoutResult.value().data),
                                      std::move(stderrResult.value().data)});
}

Failed processFailure(std::string path, int exitCode, std::string_view stderrBytes) {
  std::string message = trim(stderrBytes);
  if (message.empty()) message = "Process exited with code " + std::to_string(exitCode);
  return failed(path, std::move(message));
}

template <class A>
Result<A, FileError> classifyPlain(std::string path, const ExecResult &result,
                                   const std::function<A(std::string_view)> &success) {
  if (result.exitCode == 0) return Result<A, FileError>::ok(success(result.stdoutBytes));
  if (result.exitCode == NOT_FOUND) return Result<A, FileError>::err(NotFound{std::move(path)});
  return Result<A, FileError>::err(processFailure(std::move(path), result.exitCode, result.stderrBytes));
}

template <class A>
Result<A, FileError> classify(std::string path, const ExecResult &result,
                              const std::function<A(std::string_view)> &success) {
  if (result.exitCode == WRONG_KIND) {
    return Result<A, FileError>::err(WrongKind{std::move(path), parseType(result.stderrBytes)});
  }
  return classifyPlain(std::move(path), result, success);
}

Result<void, FileError> complete(std::string path, const ExecResult &result) {
  if (result.exitCode == 0) return Result<void, FileError>::ok();
  return Result<void, FileError>::err(processFailure(std::move(path), result.exitCode, result.stderrBytes));
}

asio::awaitable<Result<FileInfo, FileError>> statExec(std::shared_ptr<Spawner> spawner, std::string path) {
  auto result = co_await runExec(spawner, path, statScript(), {}, std::nullopt);
  if (!result) co_return Result<FileInfo, FileError>::err(std::move(result).error());
  co_return classifyPlain<FileInfo>(path, result.value(), [](std::string_view stdout) { return parseInfo(stdout); });
}

asio::awaitable<Result<FileRead, FileError>> readExec(std::shared_ptr<Spawner> spawner, std::string path,
                                                      std::optional<ReadRange> range) {
  std::vector<std::string> args;
  if (!range) {
    args.push_back("whole");
  } else {
    args = {"range", formatNumber(range->offset), formatNumber(range->length)};
  }
  auto result = co_await runExec(spawner, path, readScript(), std::move(args), std::nullopt);
  if (!result) co_return Result<FileRead, FileError>::err(std::move(result).error());
  co_return classify<FileRead>(path, result.value(), [](std::string_view stdout) {
    const size_t newline = stdout.find('\n');
    if (newline == std::string_view::npos) throw std::runtime_error("Missing read metadata header");
    return FileRead{parseInfo(stdout.substr(0, newline)), toBytes(stdout.substr(newline + 1))};
  });
}

asio::awaitable<Result<void, FileError>> writeExec(std::shared_ptr<Spawner> spawner, std::string path,
                                                   std::vector<std::uint8_t> bytes) {
  auto result = co_await runExec(spawner, path, "mkdir -p -- \"$(dirname -- \"$1\")\" && cat > \"$1\"", {},
                                 std::move(bytes));
  if (!result) co_return Result<void, FileError>::err(std::move(result).error());
  co_return complete(path, result.value());
}

asio::awaitable<Result<std::vector<DirEntry>, FileError>> listExec(std::shared_ptr<Spawner> spawner,
                                                                   std::string path) {
  auto result = co_await runExec(spawner, path, listScript(), {}, std::nullopt);
  if (!result) co_return Result<std::vector<DirEntry>, FileError>::err(std::move(result).error());
  co_return classify<std::vector<DirEntry>>(path, result.value(),
                                            [](std::string_view stdout) { return parseList(stdout); });
}

asio::awaitable<Result<void, FileError>> removeExec(std::shared_ptr<Spawner> spawner, std::string path) {
  auto result = co_await runExec(spawner, path, "rm -rf -- \"$1\"", {}, std::nullopt);
  if (!result) co_return Result<void, FileError>::err(std::move(result).error());
  co_return complete(path, result.value());
}

asio::awaitable<Result<void, FileError>> moveExec(std::shared_ptr<Spawner> spawner, std::string from,
                                                  std::string to) {
  auto result = co_await runExec(spawner, from, moveScript(), {to}, std::nullopt);
  if (!result) co_return Result<void, FileError>::err(std::move(result).error());
  if (result.value().exitCode == 0) co_return Result<void, FileError>::ok();
  if (result.value().exitCode == NOT_FOUND) co_return Result<void, FileError>::err(NotFound{from});
  co_return Result<void, FileError>::err(
      processFailure(from, result.value().exitCode, result.value().stderrBytes));
}

asio::awaitable<Result<void, FileError>> mkdirExec(std::shared_ptr<Spawner> spawner, std::string path) {
  auto result = co_await runExec(spawner, path, "mkdir -p -- \"$1\"", {}, std::nullopt);
  if (!result) co_return Result<void, FileError>::err(std::move(result).error());
  co_return complete(path, result.value());
}

asio::awaitable<Result<void, FileError>> appendExec(std::shared_ptr<Spawner> spawner, std::string path,
                                                    std::vector<std::uint8_t> bytes) {
  auto result = co_await runExec(spawner, path, "cat >> \"$1\"", {}, std::move(bytes));
  if (!result) co_return Result<void, FileError>::err(std::move(result).error());
  co_return complete(path, result.value());
}

asio::awaitable<Result<SpawnedFileExit, SpawnToFileError>> exitSpawnedFile(
    std::shared_ptr<ChildProcess> child) {
  auto all = co_await (collectOutput(child, true, EXEC_MAX_ERROR_BYTES) && drainOutput(child) && waitChild(child));
  auto &stderrResult = std::get<0>(all);
  ExitStatus status = std::get<2>(all);
  std::string stderrText;
  if (stderrResult) stderrText = std::move(stderrResult.value().data);
  if (status.signal) {
    SpawnedFileExit exit;
    exit.signal = signalName(*status.signal);
    co_return Result<SpawnedFileExit, SpawnToFileError>::ok(std::move(exit));
  }
  const int code = status.code.value_or(0);
  SpawnedFileExit exit;
  exit.code = code;
  if (code != 0) {
    const std::string outputError = trim(stderrText);
    if (!outputError.empty()) exit.outputError = outputError;
  }
  co_return Result<SpawnedFileExit, SpawnToFileError>::ok(std::move(exit));
}

void assignCallbacks(Files &base, const Files &overrides) {
  if (overrides.read) base.read = overrides.read;
  if (overrides.write) base.write = overrides.write;
  if (overrides.stat) base.stat = overrides.stat;
  if (overrides.list) base.list = overrides.list;
  if (overrides.remove) base.remove = overrides.remove;
  if (overrides.move) base.move = overrides.move;
  if (overrides.mkdir) base.mkdir = overrides.mkdir;
  if (overrides.append) base.append = overrides.append;
  if (overrides.realpath) base.realpath = overrides.realpath;
  if (overrides.stream) base.stream = overrides.stream;
  if (overrides.writeStream) base.writeStream = overrides.writeStream;
}

}  // namespace

Files execDefaults(std::shared_ptr<Spawner> spawner) {
  Files files;
  files.stat = [spawner](const std::string &path) { return statExec(spawner, path); };
  files.read = [spawner](const std::string &path, std::optional<ReadRange> range) {
    return readExec(spawner, path, range);
  };
  files.write = [spawner](const std::string &path, const std::vector<std::uint8_t> &bytes) {
    return writeExec(spawner, path, bytes);
  };
  files.list = [spawner](const std::string &path) { return listExec(spawner, path); };
  files.remove = [spawner](const std::string &path) { return removeExec(spawner, path); };
  files.move = [spawner](const std::string &from, const std::string &to) { return moveExec(spawner, from, to); };
  files.mkdir = [spawner](const std::string &path) { return mkdirExec(spawner, path); };
  files.append = [spawner](const std::string &path, const std::vector<std::uint8_t> &bytes) {
    return appendExec(spawner, path, bytes);
  };
  return files;
}

SpawnToFileFunction execSpawnToFile(std::shared_ptr<Spawner> spawner, util::media::PathFlavor paths) {
  const bool detached = !paths.isWindows();
  return [spawner, detached](SpawnToFileInput input) -> asio::awaitable<Result<SpawnedFileProcess, SpawnToFileError>> {
    using ResultType = Result<SpawnedFileProcess, SpawnToFileError>;
    if (!input.command.empty() && input.command.front() == '-') {
      co_return ResultType::err(SpawnToFileError{
          .module = "Environment",
          .method = "spawnToFile",
          .description = Json(input.command).dump() + " is not a command: it starts with \"-\"",
      });
    }
    if (!spawner) {
      co_return ResultType::err(SpawnToFileError{
          .module = "Environment",
          .method = "spawnToFile",
          .description = "spawner is unavailable",
      });
    }

    Command command;
    command.command = "sh";
    command.args = {"-c", spawnToFileScript(), "sh", input.outputFile, input.command};
    for (const auto &arg : input.args) command.args.push_back(arg);
    command.options.cwd = input.cwd;
    command.options.extendEnv = true;
    command.options.detached = detached;
    std::map<std::string, std::optional<std::string>> env;
    for (const auto &[key, value] : input.env) env[key] = value;
    command.options.env = std::move(env);

    auto spawned = co_await spawner->spawn(command);
    if (!spawned) {
      co_return ResultType::err(SpawnToFileError{
          .module = "Environment",
          .method = "spawnToFile",
          .description = spawned.error(),
      });
    }
    auto child = spawned.value();
    child->closeStdin();

    auto exit = [child]() { return exitSpawnedFile(child); };
    auto kill = [child](const std::string &name) -> Result<void, SpawnToFileError> {
      const int signal = parseSignal(name);
      if (signal == 0) {
        return Result<void, SpawnToFileError>::err(SpawnToFileError{
            .module = "Environment",
            .method = "spawnToFile",
            .description = "Unknown signal: " + name,
        });
      }
      child->kill(signal);
      return Result<void, SpawnToFileError>::ok();
    };
    co_return ResultType::ok(SpawnedFileProcess{child->pid(), std::move(exit), std::move(kill)});
  };
}

bool isCompleteFiles(const Files &files) {
  return static_cast<bool>(files.read) && static_cast<bool>(files.write) && static_cast<bool>(files.stat) &&
         static_cast<bool>(files.list) && static_cast<bool>(files.remove) && static_cast<bool>(files.move) &&
         static_cast<bool>(files.mkdir) && static_cast<bool>(files.append);
}

Files makeFiles(const Driver &driver) {
  if (driver.overrides && isCompleteFiles(*driver.overrides)) return *driver.overrides;
  Files files = execDefaults(driver.spawner);
  if (driver.overrides) assignCallbacks(files, *driver.overrides);
  return files;
}

Files makeFiles(std::shared_ptr<Spawner> spawner, std::optional<Files> overrides) {
  return makeFiles(Driver{std::move(spawner), std::move(overrides)});
}

}  // namespace lazycode::schema::environment
