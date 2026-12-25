#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../support/instructions_harness.hpp"
#include "schema/builtins_instructions.hpp"
#include "schema/location.hpp"

namespace {

using lazycode::schema::builtins_instructions::Cwd;
using lazycode::schema::builtins_instructions::Environment;
using lazycode::schema::builtins_instructions::localEnvironment;
using lazycode::schema::builtins_instructions::preferTemporary;
using lazycode::schema::builtins_instructions::Service;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

const std::string directory = "/repo/packages/core";
const std::string projectDirectory = "/repo";
const int64_t timestamp = 1780488000000LL;  // 2026-06-03T12:00:00.000Z

std::string joinLines(const std::vector<std::string> &lines) {
  std::string out;
  for (size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out.push_back('\n');
    out += lines[index];
  }
  return out;
}

std::string temporaryDirectory() {
  const char *temporary = std::getenv("TMPDIR");
  return temporary && temporary[0] ? temporary : "/tmp";
}

std::string localDate(int64_t millis) {
  const std::time_t seconds = static_cast<std::time_t>(millis / 1000);
  std::tm broken{};
  localtime_r(&seconds, &broken);
  char buffer[64];
  std::strftime(buffer, sizeof(buffer), "%a %b %d %Y", &broken);
  return buffer;
}

std::string processPlatform() {
#if defined(_WIN32)
  return "win32";
#elif defined(__APPLE__)
  return "darwin";
#elif defined(__linux__)
  return "linux";
#else
  return "unknown";
#endif
}

Environment localFacts() {
  return Environment{directory, projectDirectory, "yes", processPlatform()};
}

Service makeService(const int64_t &now, Environment environment = localFacts(),
                    std::string temporary = temporaryDirectory()) {
  return Service{
      .now = [&now] { return now; },
      .environment = std::move(environment),
      .temporaryDirectory = std::move(temporary),
  };
}

}  // namespace

TEST_CASE("loads location-scoped environment and host-local date instructions", "[builtins-instructions]") {
  int64_t now = timestamp;
  const std::string temporary = temporaryDirectory();
  const Service service = makeService(now, localFacts(), temporary);

  const Generation initialized = readInitial(service.load());
  REQUIRE(initialized.text ==
          joinLines({
              "Today's date: " + localDate(timestamp),
              "",
              "Here is some useful information about the environment you are running in:",
              "<env>",
              "  Working directory: " + directory,
              "  Workspace root folder: " + projectDirectory,
              "  Is directory a git repo: yes",
              "  Platform: " + processPlatform(),
              "</env>",
              "",
              "Prefer " + temporary +
                  " over generic system temporary directories such as /tmp; it is pre-created and approved for "
                  "external access.",
          }));
}

TEST_CASE("omits and removes the server temporary directory when running on a paired machine",
          "[builtins-instructions]") {
  int64_t now = timestamp;
  const std::string temporary = temporaryDirectory();
  const Service service = makeService(now, localFacts(), temporary);
  const Cwd remoteCwd{"gpu:/work/app", std::string("gpu")};

  const Generation remote = readInitial(service.load(remoteCwd));
  REQUIRE_FALSE(remote.values.contains("core/temp-dir"));
  REQUIRE_THAT(remote.text, !Catch::Matchers::ContainsSubstring(temporary));

  const Generation local = readInitial(service.load());
  REQUIRE(local.values.at("core/temp-dir").get<std::string>() == temporary);

  const Generation movedToRemote = readUpdate(service.load(remoteCwd), local);
  REQUIRE_FALSE(movedToRemote.values.contains("core/temp-dir"));
  REQUIRE_THAT(movedToRemote.text,
               Catch::Matchers::ContainsSubstring("The server temporary directory " + temporary +
                                                  " no longer applies while running on another machine."));

  const Generation movedBack = readUpdate(service.load(), movedToRemote);
  REQUIRE(movedBack.values.at("core/temp-dir").get<std::string>() == temporary);
  REQUIRE_THAT(movedBack.text, Catch::Matchers::ContainsSubstring(
                                   preferTemporary(temporary)));
}

TEST_CASE("updates the date without repeating unchanged environment instructions", "[builtins-instructions]") {
  int64_t now = timestamp;
  const Service service = makeService(now);

  const Generation initialized = readInitial(service.load());
  now += 24 * 60 * 60 * 1000;
  const Generation refreshed = readUpdate(service.load(), initialized);

  REQUIRE(refreshed.changed);
  REQUIRE(refreshed.text == "Today's date is now: " + localDate(timestamp + 24 * 60 * 60 * 1000));
}

TEST_CASE("does not update again within the same local calendar day", "[builtins-instructions]") {
  int64_t now = timestamp;
  const Service service = makeService(now);

  const Generation initialized = readInitial(service.load());
  now += 60 * 60 * 1000;
  const Generation refreshed = readUpdate(service.load(), initialized);

  REQUIRE_FALSE(refreshed.changed);
  REQUIRE(refreshed.text.empty());
}

TEST_CASE("environment block omits server facts for other local and paired-machine directories",
          "[builtins-instructions]") {
  const Environment local{directory, projectDirectory, "yes", "linux"};
  const std::string localBlock = joinLines({
      "<env>",
      "  Working directory: " + directory,
      "  Workspace root folder: " + projectDirectory,
      "  Is directory a git repo: yes",
      "  Platform: linux",
      "</env>",
  });

  REQUIRE(lazycode::schema::builtins_instructions::environmentBlock(std::nullopt, local) == localBlock);
  REQUIRE(lazycode::schema::builtins_instructions::environmentBlock(Cwd{directory, std::nullopt}, local) ==
          localBlock);

  REQUIRE(lazycode::schema::builtins_instructions::environmentBlock(
              Cwd{"/other/local", std::nullopt}, local) ==
          joinLines({
              "<env>",
              "  Working directory: /other/local",
              "  Platform: linux",
              "</env>",
          }));

  REQUIRE(lazycode::schema::builtins_instructions::environmentBlock(
              Cwd{"gpu:/work/app", std::string("gpu")}, local) ==
          joinLines({
              "<env>",
              "  Working directory: gpu:/work/app",
              "  Machine: gpu",
              "  Commands and relative paths run on gpu, not on this server.",
              "</env>",
          }));
}

TEST_CASE("builtins derive local environment facts from location and git state", "[builtins-instructions]") {
  lazycode::schema::location::Info info;
  info.directory = "/work/package";
  info.project = lazycode::schema::location::ProjectRef{"global", "/work", "/work"};

  const Environment withGit = localEnvironment(info, true, "linux");
  REQUIRE(withGit.directory == "/work/package");
  REQUIRE(withGit.projectDirectory == "/work");
  REQUIRE(withGit.git == "yes");
  REQUIRE(withGit.platform == "linux");

  const Environment withoutGit = localEnvironment(info, false, "darwin");
  REQUIRE(withoutGit.git == "no");
  REQUIRE(withoutGit.platform == "darwin");
}

TEST_CASE("date formatting matches local JavaScript date strings", "[builtins-instructions]") {
  REQUIRE(lazycode::schema::builtins_instructions::dateString(timestamp) == localDate(timestamp));
  REQUIRE(lazycode::schema::builtins_instructions::dateString(timestamp + 24 * 60 * 60 * 1000) ==
          localDate(timestamp + 24 * 60 * 60 * 1000));
  REQUIRE_FALSE(lazycode::schema::builtins_instructions::platformName().empty());
}
