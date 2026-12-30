#include "schema/environment_memory.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazycode::schema::environment {

namespace detail {

struct MemoryState {
  struct Node {
    FileType type = FileType::file;
    std::vector<std::uint8_t> bytes;
    std::string target;
    double mtimeMs = 0;
  };

  std::map<std::string, Node> nodes;
  std::function<double()> clock;
};

}  // namespace detail

namespace {

using detail::MemoryState;
using ResultFileRead = Result<FileRead, FileError>;
using ResultInfo = Result<FileInfo, FileError>;
using ResultList = Result<std::vector<DirEntry>, FileError>;
using ResultVoid = Result<void, FileError>;

double systemNowMs() {
  const auto elapsed = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration<double, std::milli>(elapsed).count();
}

double now(const MemoryState &state) { return state.clock ? state.clock() : systemNowMs(); }

Json errorCause(const std::string &message) {
  return Json{{"name", "Error"}, {"message", message}};
}

Failed failed(const std::string &path, const std::string &message) {
  return Failed{path, errorCause(message), std::nullopt};
}

// Mirrors path.posix.resolve("/", value): every path is rooted and normalized,
// with backslashes kept as ordinary filename characters.
std::string key(const std::string &value) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= value.size()) {
    const std::size_t slash = value.find('/', start);
    const std::size_t end = slash == std::string::npos ? value.size() : slash;
    const std::string_view part(value.data() + start, end - start);
    if (!part.empty() && part != ".") {
      if (part == "..") {
        if (!parts.empty()) parts.pop_back();
      } else {
        parts.emplace_back(part);
      }
    }
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  if (parts.empty()) return "/";
  std::string out;
  for (const auto &part : parts) {
    out.push_back('/');
    out += part;
  }
  return out;
}

// Node's path.posix.dirname, including its handling of raw relative paths and
// trailing separators for error messages.
std::string posixDirname(std::string_view path) {
  if (path.empty()) return ".";
  const bool hasRoot = path[0] == '/';
  std::ptrdiff_t end = -1;
  bool matchedSlash = true;
  for (std::ptrdiff_t index = static_cast<std::ptrdiff_t>(path.size()) - 1; index >= 1; --index) {
    if (path[static_cast<std::size_t>(index)] == '/') {
      if (!matchedSlash) {
        end = index;
        break;
      }
    } else {
      matchedSlash = false;
    }
  }
  if (end == -1) return hasRoot ? "/" : ".";
  if (hasRoot && end == 1) return "//";
  return std::string(path.substr(0, static_cast<std::size_t>(end)));
}

std::string posixBasename(const std::string &path) {
  const std::size_t slash = path.find_last_of('/');
  if (slash == std::string::npos) return path;
  return path.substr(slash + 1);
}

std::string joinAbsolute(const std::string &current, const std::string &part) {
  if (part.empty()) return current;
  if (current == "/") return "/" + part;
  return current + "/" + part;
}

// Mirrors path.posix.resolve(directory, target) for an absolute directory and
// a target that may be absolute or relative.
std::string resolveFrom(const std::string &directory, const std::string &target) {
  if (!target.empty() && target[0] == '/') return key(target);
  if (target.empty()) return key(directory);
  if (directory == "/") return key("/" + target);
  return key(directory + "/" + target);
}

std::vector<std::string> normalizedParts(const std::string &normalized) {
  std::vector<std::string> parts;
  std::size_t start = 1;
  while (start < normalized.size()) {
    const std::size_t slash = normalized.find('/', start);
    const std::size_t end = slash == std::string::npos ? normalized.size() : slash;
    if (end > start) parts.emplace_back(normalized.substr(start, end - start));
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return parts;
}

FileInfo info(const MemoryState::Node &node) {
  double size = 0;
  if (node.type == FileType::file) {
    size = static_cast<double>(node.bytes.size());
  } else if (node.type == FileType::symlink) {
    size = static_cast<double>(node.target.size());
  }
  return FileInfo{node.type, size, node.mtimeMs};
}

std::optional<std::string> resolveKey(const MemoryState &state, const std::string &value, bool followFinal,
                                      std::set<std::string> &seen) {
  const std::string normalized = key(value);
  const std::vector<std::string> parts = normalizedParts(normalized);

  std::function<std::optional<std::string>(const std::string &, std::size_t)> walk =
      [&](const std::string &current, std::size_t index) -> std::optional<std::string> {
    if (index == parts.size()) return current;
    const std::string candidate = joinAbsolute(current, parts[index]);
    const auto found = state.nodes.find(candidate);
    const bool symlink = found != state.nodes.end() && found->second.type == FileType::symlink;
    const bool finalPart = index == parts.size() - 1;
    if (!symlink || (!followFinal && finalPart)) return walk(candidate, index + 1);
    if (seen.contains(candidate)) return std::nullopt;
    seen.insert(candidate);
    const std::string target = resolveFrom(posixDirname(candidate), found->second.target);
    std::string next = target;
    for (std::size_t rest = index + 1; rest < parts.size(); ++rest) next = joinAbsolute(next, parts[rest]);
    return resolveKey(state, next, followFinal, seen);
  };

  return walk("/", 0);
}

std::optional<std::string> resolveKey(const MemoryState &state, const std::string &value, bool followFinal) {
  std::set<std::string> seen;
  return resolveKey(state, value, followFinal, seen);
}

const MemoryState::Node *lookup(const MemoryState &state, const std::string &value) {
  const auto resolved = resolveKey(state, value, false);
  const std::string actual = resolved ? *resolved : key(value);
  const auto found = state.nodes.find(actual);
  return found == state.nodes.end() ? nullptr : &found->second;
}

void requireParent(MemoryState &state, const std::string &value) {
  const std::string parentPath = posixDirname(key(value));
  const auto resolved = resolveKey(state, parentPath, true);
  const std::string actual = resolved ? *resolved : parentPath;
  const auto parent = state.nodes.find(actual);
  if (parent == state.nodes.end()) {
    throw std::runtime_error("Parent directory does not exist: " + posixDirname(value));
  }
  if (parent->second.type != FileType::directory) {
    throw std::runtime_error("Parent is not a directory: " + posixDirname(value));
  }
}

void mkdirSync(MemoryState &state, const std::string &value) {
  const auto resolved = resolveKey(state, value, false);
  const std::string target = resolved ? *resolved : key(value);
  const auto existing = state.nodes.find(target);
  if (existing != state.nodes.end()) {
    if (existing->second.type == FileType::directory) return;
    throw std::runtime_error("Path is not a directory: " + value);
  }
  const std::string parent = posixDirname(target);
  if (parent != target) mkdirSync(state, parent);
  MemoryState::Node directory;
  directory.type = FileType::directory;
  directory.mtimeMs = now(state);
  state.nodes[target] = std::move(directory);
}

asio::awaitable<ResultInfo> statOn(std::shared_ptr<MemoryState> state, std::string value) {
  const MemoryState::Node *node = lookup(*state, value);
  if (!node) co_return ResultInfo::err(NotFound{value});
  co_return ResultInfo::ok(info(*node));
}

asio::awaitable<ResultFileRead> readOn(std::shared_ptr<MemoryState> state, std::string value,
                                       std::optional<ReadRange> range) {
  if (range && !isValidReadRange(*range)) {
    co_return ResultFileRead::err(failed(value, "Invalid read range"));
  }
  const auto resolved = resolveKey(*state, value, true);
  const auto found = resolved ? state->nodes.find(*resolved) : state->nodes.end();
  if (!resolved || found == state->nodes.end()) co_return ResultFileRead::err(NotFound{value});
  const MemoryState::Node &node = found->second;
  if (node.type != FileType::file) co_return ResultFileRead::err(WrongKind{value, node.type});

  std::vector<std::uint8_t> bytes;
  if (!range) {
    bytes = node.bytes;
  } else if (range->offset < static_cast<double>(node.bytes.size())) {
    const auto start = static_cast<std::size_t>(range->offset);
    const double remaining = static_cast<double>(node.bytes.size() - start);
    const auto count = static_cast<std::size_t>(std::min(range->length, remaining));
    bytes.assign(node.bytes.begin() + static_cast<std::ptrdiff_t>(start),
                 node.bytes.begin() + static_cast<std::ptrdiff_t>(start + count));
  }
  co_return ResultFileRead::ok(FileRead{info(node), std::move(bytes)});
}

asio::awaitable<ResultVoid> writeOn(std::shared_ptr<MemoryState> state, std::string value,
                                    std::vector<std::uint8_t> bytes) {
  try {
    mkdirSync(*state, posixDirname(key(value)));
    const auto target = resolveKey(*state, value, true);
    if (!target) throw std::runtime_error("Cannot resolve symlink: " + value);
    const auto existing = state->nodes.find(*target);
    if (existing != state->nodes.end() && existing->second.type == FileType::directory) {
      throw std::runtime_error("Path is a directory: " + value);
    }
    requireParent(*state, *target);
    MemoryState::Node file;
    file.type = FileType::file;
    file.bytes = std::move(bytes);
    file.mtimeMs = now(*state);
    state->nodes[*target] = std::move(file);
  } catch (const std::exception &error) {
    co_return ResultVoid::err(failed(value, error.what()));
  }
  co_return ResultVoid::ok();
}

asio::awaitable<ResultList> listOn(std::shared_ptr<MemoryState> state, std::string value) {
  const auto resolved = resolveKey(*state, value, true);
  const std::string target = resolved ? *resolved : key(value);
  const auto found = state->nodes.find(target);
  if (found == state->nodes.end()) co_return ResultList::err(NotFound{value});
  if (found->second.type != FileType::directory) {
    co_return ResultList::err(WrongKind{value, found->second.type});
  }
  std::vector<DirEntry> entries;
  for (const auto &[entry, child] : state->nodes) {
    if (entry != target && posixDirname(entry) == target) {
      entries.push_back(DirEntry{posixBasename(entry), child.type});
    }
  }
  std::sort(entries.begin(), entries.end(),
            [](const DirEntry &left, const DirEntry &right) { return left.name < right.name; });
  co_return ResultList::ok(std::move(entries));
}

asio::awaitable<ResultVoid> removeOn(std::shared_ptr<MemoryState> state, std::string value) {
  const auto resolved = resolveKey(*state, value, false);
  const std::string target = resolved ? *resolved : key(value);
  if (target == "/") {
    state->nodes.clear();
    MemoryState::Node root;
    root.type = FileType::directory;
    root.mtimeMs = now(*state);
    state->nodes["/"] = std::move(root);
    co_return ResultVoid::ok();
  }
  const std::string prefix = target + "/";
  for (auto entry = state->nodes.begin(); entry != state->nodes.end();) {
    if (entry->first == target || entry->first.starts_with(prefix)) {
      entry = state->nodes.erase(entry);
    } else {
      ++entry;
    }
  }
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> moveOn(std::shared_ptr<MemoryState> state, std::string from, std::string to) {
  const auto resolved = resolveKey(*state, from, false);
  const std::string source = resolved ? *resolved : key(from);
  const auto sourceNode = state->nodes.find(source);
  if (sourceNode == state->nodes.end()) co_return ResultVoid::err(NotFound{from});

  try {
    if (source == "/") throw std::runtime_error("Cannot move root directory");
    const auto requestedResolved = resolveKey(*state, to, false);
    const std::string requested = requestedResolved ? *requestedResolved : key(to);
    const auto requestedNode = state->nodes.find(requested);
    const std::string destination =
        requestedNode != state->nodes.end() && requestedNode->second.type == FileType::directory
            ? joinAbsolute(requested, posixBasename(source))
            : requested;
    if (sourceNode->second.type == FileType::directory && destination.starts_with(source + "/")) {
      throw std::runtime_error("Cannot move a directory into itself: " + from);
    }
    const auto existing = state->nodes.find(destination);
    if (sourceNode->second.type == FileType::directory && existing != state->nodes.end() &&
        existing->second.type != FileType::directory) {
      throw std::runtime_error("Cannot overwrite a non-directory with a directory: " + to);
    }
    requireParent(*state, destination);

    std::vector<std::pair<std::string, MemoryState::Node>> moved;
    const std::string prefix = source + "/";
    for (const auto &[entry, child] : state->nodes) {
      if (entry == source || entry.starts_with(prefix)) moved.emplace_back(entry, child);
    }
    for (const auto &item : moved) state->nodes.erase(item.first);
    for (const auto &item : moved) {
      state->nodes[destination + item.first.substr(source.size())] = item.second;
    }
  } catch (const std::exception &error) {
    co_return ResultVoid::err(failed(from, error.what()));
  }
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> mkdirOn(std::shared_ptr<MemoryState> state, std::string value) {
  try {
    mkdirSync(*state, value);
  } catch (const std::exception &error) {
    co_return ResultVoid::err(failed(value, error.what()));
  }
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> appendOn(std::shared_ptr<MemoryState> state, std::string value,
                                     std::vector<std::uint8_t> bytes) {
  try {
    const auto resolved = resolveKey(*state, value, true);
    const std::string target = resolved ? *resolved : key(value);
    const auto current = state->nodes.find(target);
    if (current != state->nodes.end() && current->second.type != FileType::file) {
      throw std::runtime_error("Path is not a file: " + value);
    }
    if (current == state->nodes.end()) requireParent(*state, target);
    std::vector<std::uint8_t> next;
    if (current != state->nodes.end()) next = current->second.bytes;
    next.insert(next.end(), bytes.begin(), bytes.end());
    MemoryState::Node file;
    file.type = FileType::file;
    file.bytes = std::move(next);
    file.mtimeMs = now(*state);
    state->nodes[target] = std::move(file);
  } catch (const std::exception &error) {
    co_return ResultVoid::err(failed(value, error.what()));
  }
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> symlinkOn(std::shared_ptr<MemoryState> state, std::string target,
                                      std::string value) {
  try {
    requireParent(*state, value);
    const auto resolved = resolveKey(*state, value, false);
    const std::string link = resolved ? *resolved : key(value);
    MemoryState::Node node;
    node.type = FileType::symlink;
    node.target = std::move(target);
    node.mtimeMs = now(*state);
    state->nodes[link] = std::move(node);
  } catch (const std::exception &error) {
    co_return ResultVoid::err(failed(value, error.what()));
  }
  co_return ResultVoid::ok();
}

}  // namespace

std::string MemorySpawnError::message() const { return "spawn " + pathOrDescriptor; }

MemoryDriver::MemoryDriver() : MemoryDriver(std::function<double()>{}) {}

MemoryDriver::MemoryDriver(std::function<double()> clock) : state_(std::make_shared<MemoryState>()) {
  state_->clock = std::move(clock);
  MemoryState::Node root;
  root.type = FileType::directory;
  root.mtimeMs = now(*state_);
  state_->nodes["/"] = std::move(root);
}

Files MemoryDriver::files() const {
  const auto state = state_;
  Files out;
  out.read = [state](const std::string &path, std::optional<ReadRange> range) {
    return readOn(state, path, range);
  };
  out.write = [state](const std::string &path, const std::vector<std::uint8_t> &bytes) {
    return writeOn(state, path, bytes);
  };
  out.stat = [state](const std::string &path) { return statOn(state, path); };
  out.list = [state](const std::string &path) { return listOn(state, path); };
  out.remove = [state](const std::string &path) { return removeOn(state, path); };
  out.move = [state](const std::string &from, const std::string &to) { return moveOn(state, from, to); };
  out.mkdir = [state](const std::string &path) { return mkdirOn(state, path); };
  out.append = [state](const std::string &path, const std::vector<std::uint8_t> &bytes) {
    return appendOn(state, path, bytes);
  };
  return out;
}

asio::awaitable<ResultVoid> MemoryDriver::symlink(const std::string &target, const std::string &path) const {
  return symlinkOn(state_, target, path);
}

MemorySpawnError MemoryDriver::spawn(const MemoryCommand &command) const {
  const std::string description = command.standardCommand ? command.command : "pipeline";
  return MemorySpawnError{
      .module = "EnvironmentMemory",
      .method = "spawn",
      .pathOrDescriptor = description,
      .cause = failed(description, "The memory driver cannot spawn processes"),
  };
}

}  // namespace lazycode::schema::environment
