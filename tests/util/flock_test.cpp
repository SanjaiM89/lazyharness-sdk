#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <filesystem>
#include <stdexcept>
#include <string>

#include "util/flock.hpp"

using namespace lazycode::util::flock;

namespace {

struct TempRoot {
  std::string path;
  TempRoot() {
    path = (std::filesystem::temp_directory_path() /
            std::filesystem::path("opencode-flock-" + std::to_string(::getpid()) + "-" +
                                  std::to_string(counter()++)))
               .string();
    std::filesystem::create_directories(path);
    setGlobal(FlockGlobal{path});
  }
  ~TempRoot() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  static int &counter() {
    static int value = 0;
    return value;
  }
};

}  // namespace

TEST_CASE("acquires and releases a lock", "[flock]") {
  const TempRoot root;
  Lease lease = acquire("demo");
  REQUIRE(std::filesystem::is_directory(std::filesystem::path(root.path) / "locks"));
  lease.release();
  Lease again = acquire("demo");
  again.release();
}

TEST_CASE("times out while another owner holds the lock", "[flock]") {
  const TempRoot root;
  Lease held = acquire("contended");
  Options options;
  options.timeoutMs = 150;
  options.baseDelayMs = 10;
  options.maxDelayMs = 20;
  try {
    acquire("contended", options);
    FAIL("expected the second acquire to time out");
  } catch (const std::runtime_error &error) {
    REQUIRE(std::string(error.what()) == "Timed out waiting for lock: contended");
  }
  held.release();
}
