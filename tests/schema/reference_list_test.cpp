#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/reference.hpp"
#include "schema/reference_list.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::reference_list;

namespace {

reference::Source localSource(std::string path, std::optional<std::string> description = std::nullopt,
                              std::optional<bool> hidden = std::nullopt) {
  reference::LocalSource source;
  source.path = std::move(path);
  source.description = std::move(description);
  source.hidden = hidden;
  return source;
}

reference::Source gitSource(std::string repository, std::optional<std::string> branch = std::nullopt,
                            std::optional<std::string> description = std::nullopt,
                            std::optional<bool> hidden = std::nullopt) {
  reference::GitSource source;
  source.repository = std::move(repository);
  source.branch = std::move(branch);
  source.description = std::move(description);
  source.hidden = hidden;
  return source;
}

}  // namespace

TEST_CASE("lists local references and valid git references in source order", "[reference-list]") {
  SourceMap sources;
  const reference::Source docs = localSource("/docs", "Use for API documentation", true);
  const reference::Source sdk = gitSource("owner/repo", "feature/docs", "SDK documentation", true);
  const reference::Source remote = gitSource("https://gitlab.example.com/team/project.git");
  const reference::Source emptyBranch = gitSource("owner/repo", "");
  const reference::Source flagged = gitSource("owner/repo", std::nullopt, "", false);

  sources.set("docs", docs);
  sources.set("sdk", sdk);
  sources.set("remote", remote);
  sources.set("invalid", gitSource("invalid"));
  sources.set("invalid-branch", gitSource("owner/repo", "../escape"));
  sources.set("dash-branch", gitSource("owner/repo", "-main"));
  sources.set("file", gitSource("file:///docs"));
  sources.set("empty-branch", emptyBranch);
  sources.set("flagged", flagged);

  const auto infos = list(sources, "/cache");
  REQUIRE(infos.size() == 5);
  CHECK(infos[0].name == "docs");
  CHECK(infos[1].name == "sdk");
  CHECK(infos[2].name == "remote");
  CHECK(infos[3].name == "empty-branch");
  CHECK(infos[4].name == "flagged");

  CHECK(infos[0].path == "/docs");
  CHECK(infos[0].description == std::optional<std::string>("Use for API documentation"));
  CHECK(infos[0].hidden == std::optional<bool>(true));
  CHECK(infos[0].source == docs);

  CHECK(infos[1].path == "/cache/github.com/owner/repo@feature%2Fdocs");
  CHECK(infos[1].description == std::optional<std::string>("SDK documentation"));
  CHECK(infos[1].hidden == std::optional<bool>(true));
  CHECK(infos[1].source == sdk);

  // Description and hidden fields are omitted from the info when the source omits them.
  CHECK(infos[2].path == "/cache/gitlab.example.com/team/project");
  CHECK_FALSE(infos[2].description.has_value());
  CHECK_FALSE(infos[2].hidden.has_value());
  CHECK(infos[2].source == remote);
  CHECK_FALSE(encode(infos[2]).contains("description"));
  CHECK_FALSE(encode(infos[2]).contains("hidden"));

  // An empty branch is falsy upstream: it skips validation and adds no cache suffix.
  CHECK(infos[3].path == "/cache/github.com/owner/repo");
  CHECK(infos[3].source == emptyBranch);

  // Explicitly present empty description and false hidden are preserved.
  CHECK(infos[4].path == "/cache/github.com/owner/repo");
  CHECK(infos[4].description == std::optional<std::string>(""));
  CHECK(infos[4].hidden == std::optional<bool>(false));
  CHECK(infos[4].source == flagged);
  const Json encoded = encode(infos[4]);
  CHECK(encoded["description"] == "");
  CHECK(encoded["hidden"] == false);
}

TEST_CASE("keeps reference source map insertion order on replacement and removal", "[reference-list]") {
  SourceMap sources;
  sources.set("docs", localSource("/docs"));
  sources.set("sdk", gitSource("owner/repo"));

  sources.set("docs", localSource("/new"));
  REQUIRE(sources.entries().size() == 2);
  CHECK(sources.entries()[0].first == "docs");
  CHECK(sources.entries()[1].first == "sdk");
  REQUIRE(sources.get("docs") != nullptr);
  CHECK(std::get<reference::LocalSource>(*sources.get("docs")).path == "/new");
  CHECK(sources.get("missing") == nullptr);

  sources.set("extra", gitSource("owner/extra"));
  sources.remove("sdk");
  sources.remove("missing");
  REQUIRE(sources.entries().size() == 2);
  CHECK(sources.entries()[0].first == "docs");
  CHECK(sources.entries()[1].first == "extra");

  const auto infos = list(sources, "/cache");
  REQUIRE(infos.size() == 2);
  CHECK(infos[0].name == "docs");
  CHECK(infos[0].path == "/new");
  CHECK(infos[1].name == "extra");
  CHECK(infos[1].path == "/cache/github.com/owner/extra");
}
