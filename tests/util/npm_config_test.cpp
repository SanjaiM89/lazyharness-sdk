#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "util/npm_config.hpp"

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

  void write(const std::string &relative, const std::string &content) const {
    std::ofstream(path / relative) << content;
  }
};

}  // namespace

TEST_CASE("reads scoped registries from project .npmrc", "[npm-config]") {
  const TempDir tmp("lazycode-npm-config-scoped");
  tmp.write(".npmrc", "@acme:registry=https://npm.acme.test/\n");

  const auto config = lazycode::util::npm_config::load(tmp.path.string());

  REQUIRE(config["@acme:registry"] == "https://npm.acme.test/");
}

TEST_CASE("flattens boolean and list options", "[npm-config]") {
  const TempDir tmp("lazycode-npm-config-flatten");
  tmp.write(".npmrc", "ignore-scripts=true\nomit[]=dev\nomit[]=optional\n");

  const auto config = lazycode::util::npm_config::load(tmp.path.string());

  REQUIRE(config["ignoreScripts"] == true);
  REQUIRE(config["omit"] == lazycode::schema::Json::array({"dev", "optional"}));
}

TEST_CASE("normalizes configured registry without trailing slash", "[npm-config]") {
  const TempDir tmp("lazycode-npm-config-registry-slash");
  tmp.write(".npmrc", "registry=https://registry.example.test/\n");

  REQUIRE(lazycode::util::npm_config::registry(tmp.path.string()) == "https://registry.example.test");
}

TEST_CASE("leaves configured registry without trailing slash unchanged", "[npm-config]") {
  const TempDir tmp("lazycode-npm-config-registry");
  tmp.write(".npmrc", "registry=https://registry.example.test\n");

  REQUIRE(lazycode::util::npm_config::registry(tmp.path.string()) == "https://registry.example.test");
}
