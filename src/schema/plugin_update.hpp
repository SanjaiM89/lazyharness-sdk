#pragma once

#include <asio.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <string>

#include "util/keyed_mutex.hpp"
#include "util/result.hpp"

namespace lazycode::schema::plugin_update {

// How often package plugins are checked for newer versions.
inline constexpr std::int64_t interval = 24LL * 60 * 60 * 1000;

struct Change {
  std::string target;
  bool outdated = false;
  bool updating = false;

  bool operator==(const Change &) const = default;
};

// The Npm operations PluginUpdate relies on. The caller supplies the real Npm
// service in the runtime; tests inject immediate results.
struct Npm {
  std::function<asio::awaitable<lazycode::Result<bool, std::string>>(const std::string &)> check;
  std::function<asio::awaitable<lazycode::Result<void, std::string>>(const std::string &)> update;
};

using ChangeListener = std::function<void(const Change &)>;
using IntervalListener = std::function<void(std::int64_t)>;
// Receives the target and cause when npm.check fails.
using WarningListener = std::function<void(const std::string &target, const std::string &cause)>;

// Portable PluginUpdate service state machine. A check result stays fresh
// until its interval ends, however late in the interval it was checked. Checks
// and updates for one target are serialized, while different targets run
// independently. `tick` models one elapsed check interval; the scoped timer
// and PubSub streams are runtime wiring.
class Service {
 public:
  Service(Npm npm, ChangeListener onChange = {}, IntervalListener onInterval = {},
          WarningListener onWarning = {});

  // Returns whether the target is outdated. Registry failures are logged and
  // keep the previous value.
  asio::awaitable<bool> check(std::string target, bool refresh = false);

  // Publishes updating=true, runs npm.update, and always publishes the final
  // updating=false state. On success the cached status is cleared first.
  asio::awaitable<lazycode::Result<void, std::string>> update(std::string target);

  // Emits the next check interval number (1, 2, ...). Checks after it ask the
  // registry again.
  std::int64_t tick();

  [[nodiscard]] std::int64_t cycle() const { return cycle_; }

 private:
  struct Status {
    bool outdated = false;
    std::int64_t cycle = 0;
  };

  Npm npm_;
  ChangeListener onChange_;
  IntervalListener onInterval_;
  WarningListener onWarning_;
  lazycode::util::keyed_mutex::KeyedMutex locks_;
  std::map<std::string, Status> status_;
  std::int64_t cycle_ = 0;
};

}  // namespace lazycode::schema::plugin_update
