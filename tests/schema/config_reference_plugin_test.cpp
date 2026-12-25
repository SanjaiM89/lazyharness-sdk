#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>
#include <vector>

#include "schema/config_reference_plugin.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::config_reference_plugin;

namespace {

config::Entry entry(const Json &value) {
  const auto decoded = decode<config::Entry>(value);
  REQUIRE(decoded.hasValue());
  return decoded.value();
}

config::Entry document(const Json &references, const std::optional<std::string> &path = std::nullopt) {
  Json value = {{"type", "document"}, {"info", {{"references", references}}}};
  if (path) value["path"] = *path;
  return entry(value);
}

}  // namespace

TEST_CASE("reference aliases reject empty, slash, whitespace, backtick and comma",
          "[config-reference-plugin]") {
  CHECK_FALSE(validAlias(""));
  CHECK_FALSE(validAlias("a/b"));
  CHECK_FALSE(validAlias("a b"));
  CHECK_FALSE(validAlias("a\tb"));
  CHECK_FALSE(validAlias("a`b"));
  CHECK_FALSE(validAlias("a,b"));
  CHECK_FALSE(validAlias("a\u00a0b"));
  CHECK_FALSE(validAlias("a\u2003b"));
  CHECK(validAlias("docs"));
  CHECK(validAlias("my-docs_2"));
  CHECK(validAlias("caf\u00e9"));
}

TEST_CASE("config references resolve local and git sources across documents",
          "[config-reference-plugin]") {
  const std::vector<config::Entry> entries = {
      document({{"docs", "https://example.test/docs.git"},
                {"guide", {{"path", "./guide"}, {"description", "Guide docs"}, {"hidden", true}}},
                {"home", "~/refs/home"},
                {"absolute", "/opt/refs"},
                {"tilde", "~other"},
                {"bad/name", "./ignored"},
                {"branch", {{"repository", "https://example.test/branch.git"}, {"branch", "main"}}}},
               "/project/sub/opencode.json"),
      document({{"plain", "./plain"}, {"docs", "./override"}}),
  };

  const auto resolved = resolve(entries, "/workspace", "/home/user");
  REQUIRE(resolved.size() == 7);

  const auto find = [&](const std::string &name) -> const reference::Source & {
    for (const auto &[key, source] : resolved)
      if (key == name) return source;
    FAIL("missing reference " << name);
    return resolved.front().second;
  };

  const auto &docs = std::get<reference::LocalSource>(find("docs"));
  CHECK(docs.path == "/workspace/override");
  CHECK_FALSE(docs.description.has_value());
  CHECK_FALSE(docs.hidden.has_value());

  const auto &guide = std::get<reference::LocalSource>(find("guide"));
  CHECK(guide.path == "/project/sub/guide");
  CHECK(guide.description == std::optional<std::string>("Guide docs"));
  CHECK(guide.hidden == std::optional<bool>(true));

  const auto &home = std::get<reference::LocalSource>(find("home"));
  CHECK(home.path == "/home/user/refs/home");

  const auto &absolute = std::get<reference::LocalSource>(find("absolute"));
  CHECK(absolute.path == "/opt/refs");

  const auto &tilde = std::get<reference::LocalSource>(find("tilde"));
  CHECK(tilde.path == "/project/sub/~other");

  const auto &branch = std::get<reference::GitSource>(find("branch"));
  CHECK(branch.repository == "https://example.test/branch.git");
  CHECK(branch.branch == std::optional<std::string>("main"));

  const auto &plain = std::get<reference::LocalSource>(find("plain"));
  CHECK(plain.path == "/workspace/plain");
}
