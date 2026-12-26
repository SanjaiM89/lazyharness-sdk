#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/config_observers.hpp"

using namespace lazycode::schema;

namespace {

namespace co = lazycode::schema::config_observers;
using Entry = config::integration::Entry;

config::Document document(config::Info info) {
  config::Document out;
  out.info = std::move(info);
  return out;
}

config::integration::Document integrationDocument(config::Info info) {
  config::integration::Document out;
  out.info = std::move(info);
  return out;
}

config::integration::WellKnownDocument wellKnownDocument(config::Info info) {
  config::integration::WellKnownDocument out;
  out.info = std::move(info);
  return out;
}

config::Info mediaInfo(config::media::Image image) {
  config::Info info;
  config::media::Info media;
  media.image = std::move(image);
  info.media = std::move(media);
  return info;
}

config::Info toolOutputInfo(std::optional<int64_t> maxLines, std::optional<int64_t> maxBytes) {
  config::Info info;
  info.tool_output = config::tool_output::Info{maxLines, maxBytes};
  return info;
}

}  // namespace

TEST_CASE("selects image layers with integration override rules", "[config-observers]") {
  const auto integration = integrationDocument(mediaInfo(config::media::Image{
      .auto_resize = std::nullopt,
      .max_width = 512,
      .max_height = std::nullopt,
      .max_base64_bytes = std::nullopt,
  }));
  const auto local = document(mediaInfo(config::media::Image{
      .auto_resize = false,
      .max_width = std::nullopt,
      .max_height = 900,
      .max_base64_bytes = 1,
  }));
  const auto result = co::image({Entry{integration}, Entry{config::Directory{"/ignored"}}, Entry{local}});
  REQUIRE(result.size() == 1);
  CHECK_FALSE(result[0].auto_resize.value_or(true));
  CHECK_FALSE(result[0].max_width.has_value());
  CHECK(result[0].max_height == 900);
  CHECK(result[0].max_base64_bytes == 1);

  const auto earlier = document(mediaInfo(config::media::Image{
      .auto_resize = std::nullopt,
      .max_width = 1200,
      .max_height = std::nullopt,
      .max_base64_bytes = std::nullopt,
  }));
  const auto trailingIntegration = integrationDocument(mediaInfo(config::media::Image{
      .auto_resize = false,
      .max_width = std::nullopt,
      .max_height = std::nullopt,
      .max_base64_bytes = std::nullopt,
  }));
  const auto merged = co::image({Entry{earlier}, Entry{trailingIntegration}});
  REQUIRE(merged.size() == 2);
  CHECK(merged[0].max_width == 1200);
  CHECK_FALSE(merged[0].auto_resize.has_value());
  CHECK_FALSE(merged[1].auto_resize.value_or(true));
  CHECK_FALSE(merged[1].max_width.has_value());

  const auto secondIntegration = integrationDocument(mediaInfo(config::media::Image{
      .auto_resize = std::nullopt,
      .max_width = 700,
      .max_height = std::nullopt,
      .max_base64_bytes = std::nullopt,
  }));
  const auto integrationWins = co::image(
      {Entry{integration}, Entry{secondIntegration}, Entry{document(config::Info{})}});
  REQUIRE(integrationWins.size() == 1);
  CHECK(integrationWins[0].max_width == 700);

  const auto wellKnown = wellKnownDocument(mediaInfo(config::media::Image{
      .auto_resize = std::nullopt,
      .max_width = 640,
      .max_height = std::nullopt,
      .max_base64_bytes = std::nullopt,
  }));
  const auto wellKnownKept = co::image({Entry{integration}, Entry{wellKnown}});
  REQUIRE(wellKnownKept.size() == 1);
  CHECK(wellKnownKept[0].max_width == 640);

  CHECK(co::image({Entry{document(config::Info{})}}).empty());
}

TEST_CASE("maps compaction layers and keeps empty configure calls", "[config-observers]") {
  config::Info full;
  config::compaction::Info configured;
  configured.auto_ = false;
  configured.background = true;
  configured.keep = config::compaction::Keep{.tokens = 50000};
  configured.buffer = int64_t{10000};
  full.compaction = configured;

  config::Info ignoredIntegration;
  config::compaction::Info integrationCompaction;
  integrationCompaction.auto_ = true;
  ignoredIntegration.compaction = integrationCompaction;

  const auto selected = co::compaction({Entry{integrationDocument(ignoredIntegration)}, Entry{document(full)}});
  REQUIRE(selected.size() == 1);
  CHECK_FALSE(selected[0].auto_.value_or(true));
  CHECK(selected[0].background.value_or(false));
  CHECK(selected[0].keep == 50000);
  REQUIRE(selected[0].buffer.has_value());
  CHECK(std::get<int64_t>(*selected[0].buffer) == 10000);

  config::Info percentInfo;
  config::compaction::Info percent;
  percent.buffer = std::string("20%");
  percent.keep = config::compaction::Keep{};
  percentInfo.compaction = percent;
  const auto percentResult = co::compaction({Entry{document(percentInfo)}});
  REQUIRE(percentResult.size() == 1);
  REQUIRE(percentResult[0].buffer.has_value());
  CHECK(std::get<std::string>(*percentResult[0].buffer) == "20%");
  CHECK_FALSE(percentResult[0].keep.has_value());
  CHECK_FALSE(percentResult[0].auto_.has_value());

  config::Info emptyCompaction;
  emptyCompaction.compaction = config::compaction::Info{};
  const auto emptyResult = co::compaction({Entry{document(emptyCompaction)}});
  REQUIRE(emptyResult.size() == 1);
  CHECK(emptyResult[0] == co::CompactionConfigure{});

  const auto merged = co::compaction(
      {Entry{document(full)}, Entry{integrationDocument(ignoredIntegration)}});
  REQUIRE(merged.size() == 2);
  CHECK(merged[1].auto_.value_or(false));
}

TEST_CASE("finds latest tool output, snapshot and shell configuration", "[config-observers]") {
  const auto toolOutput = co::toolOutput({
      Entry{integrationDocument(toolOutputInfo(1, std::nullopt))},
      Entry{document(toolOutputInfo(2, 1000))},
      Entry{document(config::Info{})},
  });
  REQUIRE(toolOutput.has_value());
  CHECK(toolOutput->max_lines == 2);
  CHECK(toolOutput->max_bytes == 1000);

  config::Info emptyToolOutput;
  emptyToolOutput.tool_output = config::tool_output::Info{};
  const auto empty = co::toolOutput({Entry{document(emptyToolOutput)}});
  REQUIRE(empty.has_value());
  CHECK_FALSE(empty->max_lines.has_value());
  CHECK_FALSE(empty->max_bytes.has_value());
  CHECK_FALSE(co::toolOutput({}).has_value());

  config::Info disabled;
  disabled.snapshots = false;
  config::Info enabled;
  enabled.snapshots = true;
  const auto snapshots = co::snapshot(
      {Entry{document(disabled)}, Entry{document(enabled)}, Entry{document(config::Info{})}});
  REQUIRE(snapshots.has_value());
  CHECK(*snapshots);
  const auto integrationDisabled = co::snapshot(
      {Entry{document(enabled)}, Entry{integrationDocument(disabled)}});
  REQUIRE(integrationDisabled.has_value());
  CHECK_FALSE(*integrationDisabled);
  CHECK_FALSE(co::snapshot({Entry{document(config::Info{})}}).has_value());

  config::Info zsh;
  zsh.shell = "zsh";
  config::Info fish;
  fish.shell = "fish";
  config::Info emptyShell;
  emptyShell.shell = "";
  const auto shell = co::shell({Entry{document(zsh)}, Entry{document(config::Info{})}});
  REQUIRE(shell.has_value());
  CHECK(*shell == "zsh");
  CHECK_FALSE(co::shell({Entry{document(zsh)}, Entry{document(emptyShell)}}).has_value());
  const auto latest = co::shell({Entry{document(emptyShell)}, Entry{document(fish)}});
  REQUIRE(latest.has_value());
  CHECK(*latest == "fish");
  CHECK_FALSE(co::shell({}).has_value());
}

TEST_CASE("finds latest web search default", "[config-observers]") {
  config::Info random;
  random.websearch = config::websearch::Info{"random"};
  config::Info disabled;
  disabled.websearch = false;
  config::Info search;
  search.websearch = config::websearch::Info{"search"};

  const auto provider = co::websearch({Entry{document(random)}});
  REQUIRE(provider.has_value());
  REQUIRE(std::holds_alternative<std::string>(*provider));
  CHECK(std::get<std::string>(*provider) == "random");

  const auto off = co::websearch({Entry{document(random)}, Entry{document(disabled)}});
  REQUIRE(off.has_value());
  REQUIRE(std::holds_alternative<bool>(*off));
  CHECK_FALSE(std::get<bool>(*off));

  const auto overridden = co::websearch(
      {Entry{document(disabled)}, Entry{integrationDocument(search)}, Entry{document(config::Info{})}});
  REQUIRE(overridden.has_value());
  REQUIRE(std::holds_alternative<std::string>(*overridden));
  CHECK(std::get<std::string>(*overridden) == "search");

  CHECK_FALSE(co::websearch({Entry{document(config::Info{})}}).has_value());
  CHECK_FALSE(co::websearch({}).has_value());
}

TEST_CASE("collects watcher ignores and resolves worktree directories", "[config-observers]") {
  config::Info ignored;
  config::watcher::Info watcher;
  watcher.ignore = std::vector<std::string>{"**/tmp/**", "*.log"};
  ignored.watcher = watcher;
  config::Info emptyIgnore;
  emptyIgnore.watcher = config::watcher::Info{std::vector<std::string>{}};

  const auto ignores = co::locationWatcher({
      Entry{document(ignored)},
      Entry{config::Directory{"/ignored"}},
      Entry{document(config::Info{})},
      Entry{integrationDocument(emptyIgnore)},
  });
  REQUIRE(ignores.size() == 2);
  CHECK(ignores[0] == std::vector<std::string>{"**/tmp/**", "*.log"});
  CHECK(ignores[1].empty());

  config::Info home;
  home.worktree = config::worktree::Info{"~/trees"};
  config::Info relative;
  relative.worktree = config::worktree::Info{"relative/dir"};
  config::Info absolute;
  absolute.worktree = config::worktree::Info{"/abs/tree"};
  config::Info other;
  other.worktree = config::worktree::Info{"~literal"};

  const auto directories = co::worktree(
      {
          Entry{document(home)},
          Entry{config::Directory{"/ignored"}},
          Entry{integrationDocument(relative)},
          Entry{wellKnownDocument(absolute)},
          Entry{document(config::Info{})},
          Entry{document(other)},
      },
      "/home/user", "/project");
  REQUIRE(directories.size() == 4);
  CHECK(directories[0] == "/home/user/trees");
  CHECK(directories[1] == "/project/relative/dir");
  CHECK(directories[2] == "/abs/tree");
  CHECK(directories[3] == "/project/~literal");
}
