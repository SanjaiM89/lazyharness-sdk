#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <filesystem>
#include <stdexcept>
#include <string>

#include "util/effect_flock.hpp"

namespace {

namespace fs = std::filesystem;

struct TempDir {
  fs::path path;

  explicit TempDir(const std::string &name)
      : path(fs::temp_directory_path() / (name + "-" + std::to_string(::getpid()))) {
    std::error_code ignored;
    fs::remove_all(path, ignored);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;
};

}  // namespace

TEST_CASE("acquires and releases a lock", "[effect-flock]") {
  const TempDir tmp("lazycode-effect-flock");
  {
    auto lock = lazycode::util::effect_flock::acquire("key", tmp.path.string());
    lock.startHeartbeat();
    lock.release();
  }
  // Releasing removed the lock, so it can be acquired again immediately.
  auto again = lazycode::util::effect_flock::acquire("key", tmp.path.string());
  again.release();
}

TEST_CASE("times out while another owner holds the lock", "[effect-flock]") {
  const TempDir tmp("lazycode-effect-flock-timeout");
  auto held = lazycode::util::effect_flock::acquire("key", tmp.path.string());
  lazycode::util::effect_flock::Options options;
  options.timeoutMs = 20;
  REQUIRE_THROWS_AS(lazycode::util::effect_flock::acquire("key", tmp.path.string(), options),
                    lazycode::util::effect_flock::LockTimeoutError);
  held.release();
}

TEST_CASE("withLock releases on success and failure", "[effect-flock]") {
  const TempDir tmp("lazycode-effect-flock-with");
  REQUIRE(lazycode::util::effect_flock::withLock("key", [] { return 42; }, tmp.path.string()) == 42);
  REQUIRE_THROWS_AS(
      lazycode::util::effect_flock::withLock(
          "other", []() -> int { throw std::runtime_error("boom"); }, tmp.path.string()),
      std::runtime_error);
  auto again = lazycode::util::effect_flock::acquire("other", tmp.path.string());
  again.release();
}
