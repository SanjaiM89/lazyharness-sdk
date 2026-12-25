#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <string>
#include <vector>

#include "schema/builtins_instructions.hpp"
#include "schema/location_service_map.hpp"

using namespace lazycode::schema;
using lazycode::Result;

namespace {

location::Ref ref(std::string directory) {
  return location::Ref{std::move(directory), std::nullopt};
}

}  // namespace

TEST_CASE("normalizes equivalent location refs for POSIX hosts", "[location-service-map]") {
  CHECK(location_service_map::canonical(ref("/"), false).directory == "/");
  CHECK(location_service_map::canonical(ref("/a/b/"), false).directory == "/a/b");
  CHECK(location_service_map::canonical(ref("/a/b"), false).directory == "/a/b");
  CHECK(location_service_map::canonical(ref("//a//b/../c/"), false).directory == "/a/c");
  CHECK(location_service_map::canonical(ref(""), false).directory == ".");
  CHECK(location_service_map::canonical(ref("."), false).directory == ".");
  CHECK(location_service_map::canonical(ref(".."), false).directory == "..");
  CHECK(location_service_map::canonical(ref("/../../x"), false).directory == "/x");
  CHECK(location_service_map::canonical(ref("/a/./b/.."), false).directory == "/a");
  CHECK(location_service_map::canonical(ref("///"), false).directory == "/");
  CHECK(location_service_map::canonical(ref("/a//"), false).directory == "/a");
  CHECK(location_service_map::canonical(ref("a/../b/"), false).directory == "b");

  // Workspace refs keep their workspace ID and only normalize the directory.
  const location::Ref workspace{"/tmp/../work/", "wrk_test"};
  CHECK(location_service_map::canonical(workspace, false) == location::Ref{"/work", "wrk_test"});
}

TEST_CASE("normalizes equivalent location refs for Windows hosts", "[location-service-map]") {
  CHECK(location_service_map::canonical(ref("C:\\"), true).directory == "C:\\");
  CHECK(location_service_map::canonical(ref("C:\\a\\b\\"), true).directory == "C:\\a\\b");
  CHECK(location_service_map::canonical(ref("C:/a//b/../"), true).directory == "C:\\a");
  CHECK(location_service_map::canonical(ref("C:\\a\\b"), true).directory == "C:\\a\\b");
  CHECK(location_service_map::canonical(ref("a\\b\\"), true).directory == "a\\b");
  CHECK(location_service_map::canonical(ref("\\\\server\\share\\foo\\"), true).directory == "\\\\server\\share\\foo");
  // A UNC root keeps its trailing separator, while a bare share gains one.
  CHECK(location_service_map::canonical(ref("\\\\server\\share\\"), true).directory == "\\\\server\\share\\");
  CHECK(location_service_map::canonical(ref("\\\\server\\share"), true).directory == "\\\\server\\share\\");
  // Malformed UNC roots collapse like Node's path.win32.normalize.
  CHECK(location_service_map::canonical(ref("\\\\server"), true).directory == "\\server");
  CHECK(location_service_map::canonical(ref("\\\\"), true).directory == "\\");
  CHECK(location_service_map::canonical(ref("\\a\\b\\"), true).directory == "\\a\\b");
  CHECK(location_service_map::canonical(ref("C:"), true).directory == "C:.");
  CHECK(location_service_map::canonical(ref("C:.\\"), true).directory == "C:.");
  CHECK(location_service_map::canonical(ref("C:foo\\..\\bar"), true).directory == "C:bar");

  // Remote POSIX directories stay POSIX even on a Windows host.
  CHECK(location_service_map::canonical(ref("/a/b/"), true).directory == "/a/b");
  CHECK(location_service_map::canonical(ref("/"), true).directory == "/");
}

TEST_CASE("canonical uses the host platform by default", "[location-service-map]") {
  const bool windows = builtins_instructions::platformName() == "win32";
  const location::Ref input{"/a/b/", std::nullopt};
  CHECK(location_service_map::canonical(input) == location_service_map::canonical(input, windows));
  const location::Ref drive{"C:\\a\\b\\", std::nullopt};
  CHECK(location_service_map::canonical(drive) == location_service_map::canonical(drive, windows));
}

TEST_CASE("settle boots every replacement and logs the build count on success", "[location-service-map]") {
  std::vector<int> calls;
  std::vector<std::function<Result<void, std::string>()>> builds;
  for (int index = 0; index < 3; ++index) {
    builds.push_back([&calls, index]() -> Result<void, std::string> {
      calls.push_back(index);
      return Result<void, std::string>::ok();
    });
  }
  std::vector<std::size_t> logs;
  const Result<void, std::string> result = location_service_map::settle<std::string>(
      builds, [&logs](std::size_t count) { logs.push_back(count); });
  CHECK(result.hasValue());
  CHECK(calls == std::vector<int>{0, 1, 2});
  CHECK(logs == std::vector<std::size_t>{3});

  logs.clear();
  const Result<void, std::string> empty = location_service_map::settle<std::string>(
      {}, [&logs](std::size_t count) { logs.push_back(count); });
  CHECK(empty.hasValue());
  CHECK(logs == std::vector<std::size_t>{0});
}

TEST_CASE("settle returns the first failure only after all builds settle", "[location-service-map]") {
  std::vector<int> calls;
  std::vector<std::function<Result<void, std::string>()>> builds;
  builds.push_back([&calls]() -> Result<void, std::string> {
    calls.push_back(0);
    return Result<void, std::string>::err("first");
  });
  builds.push_back([&calls]() -> Result<void, std::string> {
    calls.push_back(1);
    return Result<void, std::string>::err("second");
  });
  builds.push_back([&calls]() -> Result<void, std::string> {
    calls.push_back(2);
    return Result<void, std::string>::ok();
  });
  bool logged = false;
  const Result<void, std::string> result = location_service_map::settle<std::string>(
      builds, [&logged](std::size_t) { logged = true; });
  REQUIRE_FALSE(result.hasValue());
  CHECK(result.error() == "first");
  CHECK(calls == std::vector<int>{0, 1, 2});
  CHECK_FALSE(logged);
}
