#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace lazycode::schema::pty_process {

struct Disp {
  std::function<void()> dispose;
};

struct Exit {
  int exitCode = 0;
  std::optional<std::variant<int, std::string>> signal;

  bool operator==(const Exit &) const = default;
};

struct Opts {
  std::string name;
  std::optional<int> cols;
  std::optional<int> rows;
  std::optional<std::string> cwd;
  std::optional<std::map<std::string, std::string>> env;

  bool operator==(const Opts &) const = default;
};

// The native PTY surface shared by the node-pty and bun-pty bindings.
class Proc {
 public:
  virtual ~Proc() = default;
  virtual std::int64_t pid() const = 0;
  virtual Disp onData(const std::function<void(const std::string &)> &listener) = 0;
  virtual Disp onExit(const std::function<void(const Exit &)> &listener) = 0;
  virtual void write(const std::string &data) = 0;
  virtual void resize(int cols, int rows) = 0;
  virtual void kill(const std::optional<std::string> &signal = std::nullopt) = 0;
};

struct NodeSpawnOptions {
  Opts opts;
  bool useConptyDll = false;

  bool operator==(const NodeSpawnOptions &) const = default;
};

// The loaded node-pty module.
class NodeBinding {
 public:
  virtual ~NodeBinding() = default;
  virtual std::shared_ptr<Proc> spawn(const std::string &file, const std::vector<std::string> &args,
                                      const NodeSpawnOptions &options) = 0;
};

// Node resolves OPENCODE_NODE_PTY_PATH when set (even an empty value), otherwise
// the default module specifier.
std::string nodePtyModule(const std::optional<std::string> &opencodeNodePtyPath);

// Windows single-executable builds enable ConPTY DLL loading for spawned shells.
std::shared_ptr<Proc> spawnNode(NodeBinding &pty, const std::string &file, const std::vector<std::string> &args,
                                const Opts &options, bool windows, bool singleExecutable);

// The loaded bun-pty module.
class BunBinding {
 public:
  virtual ~BunBinding() = default;
  virtual std::shared_ptr<Proc> spawn(const std::string &file, const std::vector<std::string> &args,
                                      const Opts &options) = 0;
};

// Kernel32 console controls used when preparing Bun's Windows PTY host.
class ConsoleLibrary {
 public:
  virtual ~ConsoleLibrary() = default;
  // SetConsoleCtrlHandler(null, 0); zero reports failure.
  virtual std::int32_t setConsoleCtrlHandler() = 0;
  virtual std::uint32_t lastError() = 0;
  virtual void close() = 0;
};

// On Windows, clear inherited Ctrl+C handling once at startup while always
// closing the library handle. Other platforms do not touch the library.
void initializeBun(bool windows, ConsoleLibrary &library);

std::shared_ptr<Proc> spawnBun(BunBinding &pty, const std::string &file, const std::vector<std::string> &args,
                               const Opts &options);

// workerd cannot spawn processes.
std::shared_ptr<Proc> spawnWorkerd();

}  // namespace lazycode::schema::pty_process
