#include "util/process_signal.hpp"

#include <array>
#include <atomic>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <vector>

namespace lazycode::util::process_signal {
namespace {

std::array<std::atomic<int>, 65> writeFds{};

void onSignal(int signal) {
  const int fd = writeFds[static_cast<size_t>(signal)].load(std::memory_order_relaxed);
  if (fd < 0) return;
  const char byte = 1;
  const ssize_t ignored = ::write(fd, &byte, 1);
  (void)ignored;
}

struct Entry {
  int readFd = -1;
  int writeFd = -1;
  Handler unavailable;
  std::map<uint64_t, Handler> listeners;
};

std::mutex registryMutex;
std::map<int, std::shared_ptr<Entry>> registry;
uint64_t nextListenerID = 1;

void dispatchLoop(std::shared_ptr<Entry> entry) {
  char buffer[64];
  while (true) {
    const ssize_t received = ::read(entry->readFd, buffer, sizeof(buffer));
    if (received <= 0) return;
    std::vector<Handler> listeners;
    Handler unavailable;
    {
      std::lock_guard lock(registryMutex);
      listeners.reserve(entry->listeners.size());
      for (const auto &[id, handler] : entry->listeners) listeners.push_back(handler);
      unavailable = entry->unavailable;
    }
    if (listeners.empty()) {
      if (unavailable) unavailable();
    } else {
      for (auto &listener : listeners) listener();
    }
  }
}

}  // namespace

void install(int signal, Handler unavailable) {
  std::lock_guard lock(registryMutex);
  if (registry.contains(signal)) return;
  auto entry = std::make_shared<Entry>();
  int fds[2];
  if (::pipe2(fds, O_CLOEXEC) != 0) return;
  entry->readFd = fds[0];
  entry->writeFd = fds[1];
  entry->unavailable = std::move(unavailable);
  registry[signal] = entry;
  if (signal >= 0 && static_cast<size_t>(signal) < writeFds.size())
    writeFds[static_cast<size_t>(signal)].store(entry->writeFd, std::memory_order_relaxed);
  struct sigaction action {};
  std::memset(&action, 0, sizeof(action));
  action.sa_handler = onSignal;
  sigemptyset(&action.sa_mask);
  action.sa_flags = 0;
  ::sigaction(signal, &action, nullptr);
  std::thread([entry] { dispatchLoop(entry); }).detach();
}

std::function<void()> subscribe(int signal, Handler listener) {
  std::shared_ptr<Entry> entry;
  uint64_t id = 0;
  {
    std::lock_guard lock(registryMutex);
    const auto found = registry.find(signal);
    if (found == registry.end()) return [] {};
    entry = found->second;
    id = nextListenerID++;
    entry->listeners[id] = std::move(listener);
  }
  return [entry, id] {
    std::lock_guard lock(registryMutex);
    entry->listeners.erase(id);
  };
}

}  // namespace lazycode::util::process_signal
