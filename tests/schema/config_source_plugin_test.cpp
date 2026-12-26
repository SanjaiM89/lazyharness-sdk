#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "schema/config_source_plugin.hpp"
#include "util/plugin_source_directory.hpp"

using namespace lazycode::schema;

namespace {

namespace csp = lazycode::schema::config_source_plugin;

config::plugin::Plugin addPlugin(const std::string &package,
                                 std::optional<std::map<std::string, Json>> options = std::nullopt) {
  return config::plugin::Entry{package, std::move(options)};
}

config::Document documentPlugins(const std::vector<config::plugin::Plugin> &plugins,
                                 std::optional<std::string> path = std::nullopt) {
  config::Document document;
  document.path = std::move(path);
  config::Info info;
  info.plugins = plugins;
  document.info = std::move(info);
  return document;
}

csp::SourceItem item(const std::string &root, const std::string &target) {
  return csp::SourceItem{root, csp::Operation{csp::OperationType::add, target, {}, std::nullopt}};
}

}  // namespace

TEST_CASE("parses configured plugin adds and removals", "[config-source-plugin]") {
  CHECK(csp::parse(config::plugin::Plugin{std::string{"pkg"}}) ==
        csp::Operation{csp::OperationType::add, "pkg", {}, std::nullopt});
  CHECK(csp::parse(config::plugin::Plugin{std::string{"-pkg"}}) ==
        csp::Operation{csp::OperationType::remove, "pkg", {}, std::nullopt});
  CHECK_THROWS_WITH(csp::parse(config::plugin::Plugin{std::string{"-"}}),
                    "Plugin remove operation requires a target");

  const auto entry = csp::parse(addPlugin("/plugins/a", std::map<std::string, Json>{{"enabled", Json(true)}}));
  CHECK(entry.type == csp::OperationType::add);
  CHECK(entry.target == "/plugins/a");
  CHECK(entry.options == std::map<std::string, Json>{{"enabled", Json(true)}});
  CHECK_FALSE(entry.mtime.has_value());

  const auto plain = csp::parse(addPlugin("/plugins/b"));
  CHECK(plain.options.empty());
}

TEST_CASE("resolves configured plugin targets and drops local files", "[config-source-plugin]") {
  const std::vector<config::Entry> entries{
      config::Directory{"/ignored/directory"},
      documentPlugins({
          config::plugin::Plugin{std::string{"./local"}},
          config::plugin::Plugin{std::string{"../sibling"}},
          config::plugin::Plugin{std::string{"file:///tmp/file%20plugin"}},
          addPlugin("pkg", std::map<std::string, Json>{{"k", Json(1)}}),
          config::plugin::Plugin{std::string{"-./removed"}},
          config::plugin::Plugin{std::string{"/abs/file.js"}},
          config::plugin::Plugin{std::string{"/abs/dir"}},
      }, "/project/config/opencode.jsonc"),
      documentPlugins({
          config::plugin::Plugin{std::string{"./fallback"}},
      }),
  };

  std::vector<std::string> checked;
  const csp::IsFile isFile = [&](const std::string &path) {
    checked.push_back(path);
    return path == "/abs/file.js";
  };
  const auto operations = csp::configuredOperations(entries, "/fallback", isFile);
  REQUIRE(operations.size() == 7);
  CHECK(operations[0].target == "/project/config/local");
  CHECK(operations[1].target == "/project/sibling");
  CHECK(operations[2].target == "/tmp/file plugin");
  CHECK(operations[3].target == "pkg");
  CHECK(operations[3].options == std::map<std::string, Json>{{"k", Json(1)}});
  CHECK(operations[4].type == csp::OperationType::remove);
  CHECK(operations[4].target == "./removed");
  CHECK(operations[5].target == "/abs/dir");
  CHECK(operations[6].target == "/fallback/fallback");
  CHECK(checked == std::vector<std::string>{"/project/config/local", "/project/sibling", "/tmp/file plugin",
                                             "/abs/file.js", "/abs/dir", "/fallback/fallback"});

  const std::vector<config::Entry> fallbackEntries{
      documentPlugins({config::plugin::Plugin{std::string{"./fallback"}}}),
  };
  const auto fallback = csp::configuredOperations(fallbackEntries, "/fallback", isFile);
  REQUIRE(fallback.size() == 1);
  CHECK(fallback[0].target == "/fallback/fallback");
}

TEST_CASE("discovers configured plugins from directory entries", "[config-source-plugin]") {
  namespace fs_util = lazycode::util::fs_util;
  const fs_util::Service fs(fs_util::Hooks{
      .readDirectoryEntries =
          [](const std::string &path) -> std::vector<fs_util::DirectoryEntry> {
            if (path == "/root/plugin") {
              return {{"b.js", fs_util::DirectoryEntry::Type::File},
                      {"a.ts", fs_util::DirectoryEntry::Type::File},
                      {"ignored.txt", fs_util::DirectoryEntry::Type::File},
                      {"folder", fs_util::DirectoryEntry::Type::Directory}};
            }
            if (path == "/root/plugins") {
              return {{"z.ts", fs_util::DirectoryEntry::Type::File}};
            }
            throw fs_util::PlatformError("NotFound", "ENOENT", "readDirectoryEntries", path);
          },
  });

  const std::vector<config::Entry> entries{
      documentPlugins({config::plugin::Plugin{std::string{"pkg"}}}),
      config::Directory{"/root"},
  };
  const auto items = csp::discover(entries, fs);
  REQUIRE(items.size() == 4);
  CHECK(items[0] == item("/root", "/root/plugin/a.ts"));
  CHECK(items[1] == item("/root", "/root/plugin/b.js"));
  CHECK(items[2] == item("/root", "/root/plugin/folder"));
  CHECK(items[3] == item("/root", "/root/plugins/z.ts"));
}

TEST_CASE("nested worktree plugins shadow canonical checkout copies", "[config-source-plugin]") {
  const csp::ShadowContext context{true, "/repo/.worktrees/feature", "/repo"};
  const std::vector<csp::SourceItem> items{
      item("/repo/.opencode", "/repo/.opencode/plugin/shared.ts"),
      item("/repo/.worktrees/feature/.opencode", "/repo/.worktrees/feature/.opencode/plugin/shared.ts"),
      item("/repo/.opencode", "/repo/.opencode/plugin/parent-only.ts"),
  };
  const auto resolved = csp::shadowNestedWorktree(context, items);
  REQUIRE(resolved.size() == 2);
  CHECK(resolved[0].target == "/repo/.worktrees/feature/.opencode/plugin/shared.ts");
  CHECK(resolved[1].target == "/repo/.opencode/plugin/parent-only.ts");

  const auto all = [&](const csp::ShadowContext &ctx) {
    return csp::shadowNestedWorktree(ctx, items);
  };
  CHECK(all(csp::ShadowContext{false, "/repo/.worktrees/feature", "/repo"}).size() == 3);
  CHECK(all(csp::ShadowContext{true, "/repo", "/repo"}).size() == 3);
  CHECK(all(csp::ShadowContext{true, "/other/feature", "/repo"}).size() == 3);
  CHECK(all(csp::ShadowContext{true, "/link/repo", "/link/repo"}).size() == 3);

  const csp::Resolve symlinked = [](const std::string &path) {
    if (path == "/link/repo") return std::string("/real/repo");
    if (path == "/link/repo/.worktrees/feature") return std::string("/real/repo/.worktrees/feature");
    return path;
  };
  const csp::ShadowContext linked{true, "/link/repo/.worktrees/feature", "/link/repo"};
  const std::vector<csp::SourceItem> linkedItems{
      item("/link/repo/.opencode", "/link/repo/.opencode/plugin/shared.ts"),
      item("/link/repo/.worktrees/feature/.opencode", "/link/repo/.worktrees/feature/.opencode/plugin/shared.ts"),
  };
  const auto kept = csp::shadowNestedWorktree(linked, linkedItems, symlinked);
  REQUIRE(kept.size() == 1);
  CHECK(kept[0].target == "/link/repo/.worktrees/feature/.opencode/plugin/shared.ts");

  const csp::ShadowContext sameRoot{true, "/repo/.worktrees/feature", "/repo"};
  const auto untouched = csp::shadowNestedWorktree(sameRoot,
                                                   {item("/repo/other", "/repo/other/plugin/shared.ts"),
                                                    item("/repo/.worktrees/feature/other",
                                                         "/repo/.worktrees/feature/other/plugin/shared.ts")});
  CHECK(untouched.size() == 2);
}
