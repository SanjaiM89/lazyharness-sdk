#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include "client/service_probe.hpp"

using namespace lazycode::client::service;

namespace {

LocalService service(std::string state, bool compatible, std::optional<std::string> version = std::nullopt) {
  LocalService out;
  out.info = Info{std::nullopt, version, "http://127.0.0.1:4096", 4242, std::nullopt};
  out.endpoint = Endpoint{"http://127.0.0.1:4096", std::nullopt};
  out.state = std::move(state);
  out.compatible = compatible;
  out.version = std::move(version);
  return out;
}

}  // namespace

TEST_CASE("a missing health endpoint fails unless the caller requires a different version", "[client-service]") {
  const std::string protocolError =
      "Background service uses an incompatible health protocol. Update this client or explicitly restart the "
      "service.";
  const LocalService missing = service("ready", false, "2.0.0");
  const DiscoverOptions none{};
  REQUIRE(decide(missing, none) == Decision{Decision::Tag::fail, std::nullopt, protocolError});
  REQUIRE(decide(missing, DiscoverOptions{std::nullopt, VersionRequirement::exactVersion("2.0.0")}) ==
          Decision{Decision::Tag::fail, std::nullopt, protocolError});
  REQUIRE(decide(missing, DiscoverOptions{std::nullopt, VersionRequirement::matches(
                                                                 [](const std::string &v) { return v.starts_with("2."); })}) ==
          Decision{Decision::Tag::fail, std::nullopt, protocolError});
  REQUIRE(decide(missing, DiscoverOptions{std::nullopt, VersionRequirement::exactVersion("3.0.0")}) ==
          Decision{Decision::Tag::replace, std::string("handoff"), std::nullopt});
  const LocalService noVersion = service("ready", false);
  REQUIRE(decide(noVersion, DiscoverOptions{std::nullopt, VersionRequirement::exactVersion("3.0.0")}) ==
          Decision{Decision::Tag::replace, std::string("handoff"), std::nullopt});
}

TEST_CASE("a compatible service is reused when ready, awaited while starting, and fails when it failed",
          "[client-service]") {
  REQUIRE(decide(service("ready", true, "2.0.0"), DiscoverOptions{}) ==
          Decision{Decision::Tag::reuse, std::nullopt, std::nullopt});
  REQUIRE(decide(service("waiting", true, "2.0.0"), DiscoverOptions{std::nullopt, VersionRequirement::exactVersion("2.0.0")}) ==
          Decision{Decision::Tag::wait, std::nullopt, std::nullopt});
  REQUIRE(decide(service("failed", true, "2.0.0"), DiscoverOptions{}) ==
          Decision{Decision::Tag::fail, std::nullopt, std::string("Background service failed to start")});
}

TEST_CASE("a version mismatch replaces the service, handing off terminals only when it is ready", "[client-service]") {
  const DiscoverOptions require = {std::nullopt, VersionRequirement::exactVersion("2.0.0")};
  REQUIRE(decide(service("ready", true, "1.0.0"), require) ==
          Decision{Decision::Tag::replace, std::string("handoff"), std::nullopt});
  REQUIRE(decide(service("waiting", true, "1.0.0"), require) ==
          Decision{Decision::Tag::replace, std::string("clear"), std::nullopt});
  REQUIRE(decide(service("failed", true, "1.0.0"), require) ==
          Decision{Decision::Tag::replace, std::string("clear"), std::nullopt});
}

namespace {

struct ScopedEnv {
  std::optional<std::string> saved;
  bool existed = false;
  ScopedEnv() {
    if (const char *value = std::getenv("XDG_STATE_HOME")) {
      existed = true;
      saved = value;
    }
  }
  ~ScopedEnv() {
    if (existed)
      setenv("XDG_STATE_HOME", saved->c_str(), 1);
    else
      unsetenv("XDG_STATE_HOME");
  }
};

std::string expectedHome() {
  const char *home = std::getenv("HOME");
  return (std::filesystem::path(home ? home : "") / ".local" / "state" / "opencode" / "service.json").string();
}

}  // namespace

TEST_CASE("an unset XDG_STATE_HOME resolves under the home state directory", "[client-service]") {
  ScopedEnv guard;
  unsetenv("XDG_STATE_HOME");
  REQUIRE(fallback() == expectedHome());
}

TEST_CASE("an empty XDG_STATE_HOME resolves like an unset one", "[client-service]") {
  ScopedEnv guard;
  setenv("XDG_STATE_HOME", "", 1);
  REQUIRE(fallback() == expectedHome());
}

TEST_CASE("an absolute XDG_STATE_HOME is used as the state directory", "[client-service]") {
  ScopedEnv guard;
  setenv("XDG_STATE_HOME", "/tmp/opencode-state", 1);
  REQUIRE(fallback() ==
          (std::filesystem::path("/tmp/opencode-state") / "opencode" / "service.json").string());
}
