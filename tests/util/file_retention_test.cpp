#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/file_retention.hpp"

using namespace lazycode::util::file_retention;

TEST_CASE("file retention removes only files older than the retention window") {
  const std::map<std::string, std::optional<int64_t>> mtimes{
      {"old", 8000}, {"boundary", 9000}, {"recent", 9500}, {"missing", std::nullopt}, {"error", std::nullopt}};
  std::vector<std::string> removed;
  Fs fs{
      .mtimeMillis =
          [&](const std::string &file) -> std::optional<int64_t> {
        if (file == "error") throw std::runtime_error("stat failed");
        return mtimes.at(file);
      },
      .remove = [&](const std::string &file) { removed.push_back(file); },
  };
  const std::vector<std::string> files{"old", "boundary", "recent", "missing", "error"};

  cleanup(fs, files, 1000, 10000);

  CHECK(removed == std::vector<std::string>{"old"});
}

TEST_CASE("file retention ignores remove failures and continues") {
  std::vector<std::string> attempted;
  Fs fs{
      .mtimeMillis = [](const std::string &) -> std::optional<int64_t> { return 1; },
      .remove =
          [&](const std::string &file) {
        attempted.push_back(file);
        if (file == "first") throw std::runtime_error("busy");
      },
  };

  cleanup(fs, {"first", "second", "third"}, 1000, 10000);

  CHECK(attempted == std::vector<std::string>{"first", "second", "third"});
}

TEST_CASE("file retention handles empty lists and zero retention") {
  int calls = 0;
  Fs fs{
      .mtimeMillis =
          [&](const std::string &file) -> std::optional<int64_t> {
        calls++;
        return file == "same" ? 10000 : 9999;
      },
      .remove = [](const std::string &) {},
  };

  cleanup(fs, {}, 1000, 10000);
  CHECK(calls == 0);

  std::vector<std::string> removed;
  fs.remove = [&](const std::string &file) { removed.push_back(file); };
  cleanup(fs, {"same", "older"}, 0, 10000);
  CHECK(removed == std::vector<std::string>{"older"});
  CHECK(calls == 2);
}
