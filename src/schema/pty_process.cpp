#include "schema/pty_process.hpp"

#include <stdexcept>
#include <utility>

namespace lazycode::schema::pty_process {

namespace {

class ForwardedProc final : public Proc {
 public:
  explicit ForwardedProc(std::shared_ptr<Proc> target) : target_(std::move(target)) {}

  std::int64_t pid() const override { return target_->pid(); }
  Disp onData(const std::function<void(const std::string &)> &listener) override {
    return target_->onData(listener);
  }
  Disp onExit(const std::function<void(const Exit &)> &listener) override { return target_->onExit(listener); }
  void write(const std::string &data) override { target_->write(data); }
  void resize(int cols, int rows) override { target_->resize(cols, rows); }
  void kill(const std::optional<std::string> &signal) override { target_->kill(signal); }

 private:
  std::shared_ptr<Proc> target_;
};

}  // namespace

std::string nodePtyModule(const std::optional<std::string> &opencodeNodePtyPath) {
  if (opencodeNodePtyPath) return *opencodeNodePtyPath;
  return "@lydell/node-pty";
}

std::shared_ptr<Proc> spawnNode(NodeBinding &pty, const std::string &file, const std::vector<std::string> &args,
                                const Opts &options, bool windows, bool singleExecutable) {
  NodeSpawnOptions spawnOptions{options, windows && singleExecutable};
  return std::make_shared<ForwardedProc>(pty.spawn(file, args, spawnOptions));
}

void initializeBun(bool windows, ConsoleLibrary &library) {
  if (!windows) return;
  struct Close {
    ConsoleLibrary &library;
    ~Close() { library.close(); }
  } close{library};
  if (library.setConsoleCtrlHandler() == 0) {
    throw std::runtime_error("Failed to enable PTY Ctrl+C handling: Windows error " +
                             std::to_string(library.lastError()));
  }
}

std::shared_ptr<Proc> spawnBun(BunBinding &pty, const std::string &file, const std::vector<std::string> &args,
                               const Opts &options) {
  return std::make_shared<ForwardedProc>(pty.spawn(file, args, options));
}

std::shared_ptr<Proc> spawnWorkerd() {
  throw std::runtime_error("Pseudo-terminals are unavailable on the workerd runtime");
}

}  // namespace lazycode::schema::pty_process
