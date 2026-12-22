#include "util/flock.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <thread>
#include <variant>

#include <nlohmann/json.hpp>

#include "util/hash.hpp"
#include "util/session_title_fallback.hpp"
#include "util/uuid.hpp"

namespace lazycode::util::flock {
namespace {

std::optional<FlockGlobal> &global() {
  static std::optional<FlockGlobal> value;
  return value;
}

struct Opts {
  double staleMs = 60000;
  double timeoutMs = 5 * 60000;
  double baseDelayMs = 100;
  double maxDelayMs = 2000;
};

double wall() {
  return static_cast<double>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
          .count());
}

double mono() {
  return static_cast<double>(
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count()) /
         1000.0;
}

void sleepMs(double ms, const std::stop_token &signal) {
  if (!signal.stop_possible()) {
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms));
    return;
  }
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double, std::milli>(ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (signal.stop_requested()) throw AbortError();
    const auto remaining =
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(deadline - std::chrono::steady_clock::now());
    const auto slice = std::min(
        remaining, std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::milliseconds(10)));
    std::this_thread::sleep_for(slice);
  }
  if (signal.stop_requested()) throw AbortError();
}

void throwIfAborted(const std::stop_token &signal) {
  if (signal.stop_requested()) throw AbortError();
}

double jitter(double ms) {
  static std::mt19937 engine(std::random_device{}());
  const auto amount = static_cast<int64_t>(std::floor(ms * 0.3));
  std::uniform_int_distribution<int64_t> distribution(-amount, amount);
  return std::max(0.0, ms + static_cast<double>(distribution(engine)));
}

bool deleting(int error) {
  // Windows answers EPERM for a path whose deletion hasn't finished.
  (void)error;
  return false;
}

std::optional<double> mtimeMs(const std::string &file) {
  struct stat info;
  if (::stat(file.c_str(), &info) != 0) {
    if (errno == ENOENT || errno == ENOTDIR) return std::nullopt;
    throw std::system_error(errno, std::generic_category(), "stat " + file);
  }
  return static_cast<double>(info.st_mtim.tv_sec) * 1000.0 + static_cast<double>(info.st_mtim.tv_nsec) / 1e6;
}

void makeLockDir(const std::string &lockDir, int attempt = 0) {
  if (::mkdir(lockDir.c_str(), 0700) == 0) return;
  const int error = errno;
  if (!deleting(error) || attempt >= 8) throw std::system_error(error, std::generic_category(), "mkdir " + lockDir);
  sleepMs(10.0 * std::pow(2.0, attempt), {});
  makeLockDir(lockDir, attempt + 1);
}

bool stale(const std::string &lockDir, const std::string &heartbeatPath, const std::string &metaPath,
           double staleMs) {
  const double now = wall();
  if (const auto heartbeat = mtimeMs(heartbeatPath)) return now - *heartbeat > staleMs;
  if (const auto meta = mtimeMs(metaPath)) return now - *meta > staleMs;
  const auto dir = mtimeMs(lockDir);
  if (!dir) return false;
  return now - *dir > staleMs;
}

void writeExclusive(const std::string &file, const std::string &content) {
  const int handle = ::open(file.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
  if (handle < 0) throw std::system_error(errno, std::generic_category(), "open " + file);
  size_t written = 0;
  while (written < content.size()) {
    const ssize_t count = ::write(handle, content.data() + written, content.size() - written);
    if (count < 0) {
      ::close(handle);
      throw std::system_error(errno, std::generic_category(), "write " + file);
    }
    written += static_cast<size_t>(count);
  }
  ::close(handle);
}

void touch(const std::string &file) {
  struct timeval times[2];
  ::gettimeofday(&times[0], nullptr);
  times[1] = times[0];
  ::utimes(file.c_str(), times);
}

std::string hostname() {
  char buffer[256] = {};
  if (::gethostname(buffer, sizeof(buffer) - 1) != 0) return "unknown";
  return buffer;
}

struct Handle {
  std::string token;
  std::string metaPath;
  std::string heartbeatPath;
  std::string lockDir;
};

struct Owned {
  Handle handle;
  bool acquired = true;
};

std::variant<Owned, std::monostate> tryAcquireLockDir(const std::string &lockDir, const Opts &opts) {
  const std::string token = uuid();
  const std::string metaPath = lockDir + "/meta.json";
  const std::string heartbeatPath = lockDir + "/heartbeat";

  try {
    makeLockDir(lockDir);
  } catch (const std::system_error &error) {
    if (error.code().value() != EEXIST) throw;
    if (!stale(lockDir, heartbeatPath, metaPath, opts.staleMs)) return std::monostate{};
    const std::string breakerPath = lockDir + ".breaker";
    if (::mkdir(breakerPath.c_str(), 0700) != 0) {
      const int claimError = errno;
      if (claimError == EEXIST) {
        if (const auto breaker = mtimeMs(breakerPath); breaker && wall() - *breaker > opts.staleMs) {
          std::error_code ignored;
          std::filesystem::remove_all(breakerPath, ignored);
        }
        return std::monostate{};
      }
      if (claimError == ENOENT || claimError == ENOTDIR || deleting(claimError)) return std::monostate{};
      throw std::system_error(claimError, std::generic_category(), "mkdir " + breakerPath);
    }
    try {
      // Breaker ownership ensures only one contender performs stale cleanup.
      if (!stale(lockDir, heartbeatPath, metaPath, opts.staleMs)) return std::monostate{};
      std::error_code ignored;
      std::filesystem::remove_all(lockDir, ignored);
      try {
        makeLockDir(lockDir);
      } catch (const std::system_error &retryError) {
        const int retryCode = retryError.code().value();
        if (retryCode == EEXIST || retryCode == ENOTEMPTY) return std::monostate{};
        throw;
      }
    } catch (...) {
      std::error_code ignored;
      std::filesystem::remove_all(breakerPath, ignored);
      throw;
    }
    std::error_code ignored;
    std::filesystem::remove_all(breakerPath, ignored);
  }

  const nlohmann::json meta = {{"token", token},
                               {"pid", ::getpid()},
                               {"hostname", hostname()},
                               {"createdAt", session_title_fallback::isoString(static_cast<int64_t>(wall()))}};
  try {
    writeExclusive(heartbeatPath, "");
  } catch (...) {
    std::error_code ignored;
    std::filesystem::remove_all(lockDir, ignored);
    throw std::runtime_error("Lock acquired but heartbeat already existed (possible compromise).");
  }
  try {
    writeExclusive(metaPath, meta.dump(2));
  } catch (...) {
    std::error_code ignored;
    std::filesystem::remove_all(lockDir, ignored);
    throw std::runtime_error("Lock acquired but meta.json already existed (possible compromise).");
  }
  return Owned{Handle{token, metaPath, heartbeatPath, lockDir}};
}

Owned acquireLockDir(const std::string &lockDir, const std::string &key, const Wait &onWait,
                     const std::stop_token &signal, const Opts &opts) {
  const double stop = mono() + opts.timeoutMs;
  int attempt = 0;
  double waited = 0;
  double delay = opts.baseDelayMs;
  while (true) {
    throwIfAborted(signal);
    auto result = tryAcquireLockDir(lockDir, opts);
    if (auto *owned = std::get_if<Owned>(&result)) return *owned;
    if (mono() > stop) throw std::runtime_error("Timed out waiting for lock: " + key);
    attempt += 1;
    const double ms = jitter(delay);
    if (onWait) onWait(WaitEvent{key, attempt, ms, waited});
    sleepMs(ms, signal);
    waited += ms;
    delay = std::min(opts.maxDelayMs, std::floor(delay * 1.7));
  }
}

}  // namespace

AbortError::AbortError() : std::runtime_error("Aborted") {}

struct Lease::State {
  Handle handle;
  std::jthread heartbeat;
};

Lease::Lease(std::shared_ptr<State> state) : state_(std::move(state)) {}

Lease::Lease(Lease &&other) noexcept : state_(std::move(other.state_)) {}
Lease &Lease::operator=(Lease &&other) noexcept {
  if (this != &other) {
    if (state_) {
      state_->heartbeat.request_stop();
      if (state_->heartbeat.joinable()) state_->heartbeat.join();
    }
    state_ = std::move(other.state_);
  }
  return *this;
}

Lease::~Lease() {
  if (!state_) return;
  state_->heartbeat.request_stop();
  if (state_->heartbeat.joinable()) state_->heartbeat.join();
}

void Lease::startHeartbeat(std::optional<double> intervalMs) {
  if (!state_ || state_->heartbeat.joinable()) return;
  const double interval = intervalMs.value_or(std::max(100.0, std::floor(60000.0 / 3)));
  const std::shared_ptr<State> state = state_;
  state->heartbeat = std::jthread([state, interval](std::stop_token stop) {
    while (!stop.stop_requested()) {
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double, std::milli>(interval);
      while (!stop.stop_requested() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
      }
      if (stop.stop_requested()) return;
      touch(state->handle.heartbeatPath);
    }
  });
}

void Lease::release() {
  if (!state_) return;
  state_->heartbeat.request_stop();
  if (state_->heartbeat.joinable()) state_->heartbeat.join();
  std::string raw;
  {
    std::ifstream input(state_->handle.metaPath, std::ios::binary);
    if (!input) throw std::runtime_error("Refusing to release: lock is compromised (metadata missing).");
    raw.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
  }
  nlohmann::json parsed;
  try {
    parsed = nlohmann::json::parse(raw);
  } catch (const std::exception &) {
    throw std::runtime_error("Refusing to release: lock is compromised (metadata invalid).");
  }
  const std::string token = parsed.is_object() && parsed.contains("token") && parsed["token"].is_string()
                                ? parsed["token"].get<std::string>()
                                : "";
  if (token != state_->handle.token) throw std::runtime_error("Refusing to release: lock token mismatch (not the owner).");
  std::error_code ignored;
  std::filesystem::remove_all(state_->handle.lockDir, ignored);
  state_.reset();
}

void setGlobal(const FlockGlobal &globalValue) { global() = globalValue; }

Lease acquire(const std::string &key, const Options &options) {
  throwIfAborted(options.signal);
  Opts opts;
  if (options.staleMs) opts.staleMs = *options.staleMs;
  if (options.timeoutMs) opts.timeoutMs = *options.timeoutMs;
  if (options.baseDelayMs) opts.baseDelayMs = *options.baseDelayMs;
  if (options.maxDelayMs) opts.maxDelayMs = *options.maxDelayMs;
  std::string dir;
  if (options.dir) {
    dir = *options.dir;
  } else {
    if (!global()) throw std::runtime_error("Flock global not set");
    dir = global()->state + "/locks";
  }
  std::error_code error;
  std::filesystem::create_directories(dir, error);
  if (error) throw std::system_error(error, "mkdir " + dir);
  const std::string lockfile = dir + "/" + hash::fast(key) + ".lock";
  const Owned owned = acquireLockDir(lockfile, key, options.onWait, options.signal, opts);
  auto state = std::make_shared<Lease::State>();
  state->handle = owned.handle;
  Lease lease(state);
  lease.startHeartbeat(std::max(100.0, std::floor(opts.staleMs / 3)));
  return lease;
}

}  // namespace lazycode::util::flock
