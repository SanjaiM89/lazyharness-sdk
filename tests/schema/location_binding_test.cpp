#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/location_binding.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::location_binding;

TEST_CASE("location binding resolves the current project and vcs information", "[location-binding]") {
  int isDirCalls = 0;
  bool sawPersist = false;
  bool sawLocal = true;
  const location::Ref ref{.directory = "/repo/packages/app", .workspaceID = "wrk_test"};
  Services services{
      .hostAvailable = false,
      .isDir =
          [&](const std::string &) {
            ++isDirCalls;
            return false;
          },
      .resolve =
          [&](const std::string &directory, bool persist, bool local) {
            CHECK(directory == "/repo/packages/app");
            sawPersist = persist;
            sawLocal = local;
            return Resolved{
                .id = "project",
                .directory = "/repo",
                .canonical = "/main/repo",
                .vcs = project::Vcs{.type = "git", .store = "/repo/.git"},
            };
          },
  };

  const Interface location = bind(ref, services);
  CHECK(isDirCalls == 0);
  CHECK(sawPersist == true);
  CHECK(sawLocal == false);
  CHECK(location.directory == "/repo/packages/app");
  CHECK(location.workspaceID == "wrk_test");
  CHECK(location.project == location::ProjectRef{"project", "/repo", "/main/repo"});
  REQUIRE(location.vcs.has_value());
  CHECK(location.vcs->type == "git");
  CHECK(location.vcs->store == "/repo/.git");
}

TEST_CASE("location binding persists a local path only when it is an existing directory", "[location-binding]") {
  struct Case {
    bool hostAvailable;
    bool existing;
    bool expectedLocal;
    bool expectedPersist;
  };
  for (const Case &scenario : std::vector<Case>{
           Case{.hostAvailable = true, .existing = true, .expectedLocal = true, .expectedPersist = true},
           Case{.hostAvailable = true, .existing = false, .expectedLocal = true, .expectedPersist = false},
           Case{.hostAvailable = false, .existing = true, .expectedLocal = false, .expectedPersist = false},
       }) {
    int isDirCalls = 0;
    bool sawPersist = false;
    bool sawLocal = true;
    const location::Ref ref{.directory = "/project", .workspaceID = std::nullopt};
    Services services{
        .hostAvailable = scenario.hostAvailable,
        .isDir =
            [&](const std::string &directory) {
              CHECK(directory == "/project");
              ++isDirCalls;
              return scenario.existing;
            },
        .resolve =
            [&](const std::string &directory, bool persist, bool local) {
              sawPersist = persist;
              sawLocal = local;
              return Resolved{.id = "project",
                              .directory = directory,
                              .canonical = directory,
                              .vcs = std::nullopt};
            },
    };

    const Interface location = bind(ref, services);
    CHECK(sawPersist == scenario.expectedPersist);
    CHECK(sawLocal == scenario.expectedLocal);
    CHECK(isDirCalls == (scenario.expectedLocal ? 1 : 0));
    CHECK(location.directory == "/project");
    CHECK_FALSE(location.workspaceID.has_value());
    CHECK(location.project == location::ProjectRef{"project", "/project", "/project"});
    CHECK_FALSE(location.vcs.has_value());
  }
}
