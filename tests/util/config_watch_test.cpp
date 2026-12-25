#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "util/config_watch.hpp"
#include "util/fs_util.hpp"

using namespace lazycode::util::config_watch;
namespace fs = std::filesystem;

namespace {

std::string resolve(const std::string &name) { return fs::absolute(name).lexically_normal().string(); }

Sources sourcesFor(const std::string &project, const std::string &root) {
  Sources sources;
  sources.direct = {resolve(project + "/opencode.json"), resolve(project + "/opencode.jsonc")};
  sources.project = {Sources::System{root, false}};
  sources.claude = {resolve(project + "/.claude")};
  sources.agents = {resolve(project + "/.agents")};
  return sources;
}

}  // namespace

TEST_CASE("groups missing candidates and keeps parent watches when roots appear", "[config-watch]") {
  const std::string project = resolve("watch-plan-project");
  const std::string root = resolve(project + "/.opencode");
  const Sources sources = sourcesFor(project, root);

  const auto missing = plan(sources);
  REQUIRE(missing == std::vector<WatchInput>{
                         {project, "entries", {".agents", ".claude", ".opencode", "opencode.json", "opencode.jsonc"}, {}}});

  const std::string system = resolve(project + "/system-opencode");
  Sources present = sources;
  present.system = Sources::System{system, true};
  present.project = {Sources::System{root, true}};
  const auto presentPlan = plan(present);
  REQUIRE(presentPlan ==
          std::vector<WatchInput>{
              {system, "directory", {}, lazycode::util::fs_util::ignoreGlobs()},
              {root, "directory", {}, lazycode::util::fs_util::ignoreGlobs()},
              {project,
               "entries",
               {".agents", ".claude", ".opencode", "opencode.json", "opencode.jsonc", "system-opencode"},
               {}},
          });
}

TEST_CASE("adds exact watches for explicit files only when not already covered", "[config-watch]") {
  const std::string project = resolve("watch-plan-project");
  const std::string root = resolve(project + "/.opencode");
  const Sources sources = sourcesFor(project, root);

  Sources directExplicit = sources;
  directExplicit.explicitPath = sources.direct[0];
  REQUIRE(plan(directExplicit) == plan(sources));

  Sources present = sources;
  present.project = {Sources::System{root, true}};
  Sources presentExplicit = present;
  presentExplicit.explicitPath = resolve(root + "/custom.json");
  REQUIRE(plan(presentExplicit) == plan(present));

  const std::string directory = resolve("watch-plan-external");
  Sources external = sources;
  external.explicitPath = resolve(directory + "/custom.json");
  const auto externalPlan = plan(external);
  REQUIRE(std::find(externalPlan.begin(), externalPlan.end(),
                    WatchInput{directory, "entries", {"custom.json"}, {}}) != externalPlan.end());
}

TEST_CASE("builds the config input predicate from roots and references", "[config-watch]") {
  const std::string project = resolve("watch-inputs-project");
  const std::string root = resolve(project + "/.opencode");
  Sources sources = sourcesFor(project, root);
  sources.system = Sources::System{resolve(project + "/system-opencode"), true};
  const auto predicate = inputs(sources, {resolve(project + "/referenced.json")});
  REQUIRE(predicate(resolve(project + "/opencode.json")));
  REQUIRE(predicate(resolve(root)));
  REQUIRE(predicate(resolve(root + "/opencode.jsonc")));
  REQUIRE(predicate(resolve(project + "/system-opencode/opencode.json")));
  REQUIRE(predicate(resolve(project + "/referenced.json")));
  REQUIRE_FALSE(predicate(resolve(project + "/other.json")));
  REQUIRE(predicate(resolve(project + "/OPENCODE.JSON")));
}
