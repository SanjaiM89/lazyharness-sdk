#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/flag.hpp"
#include "schema/config/flag_resolve.hpp"

using namespace lazycode::schema::config;
using lazycode::schema::config::flag_resolve::Input;
using lazycode::schema::config::flag_resolve::resolve;
using lazycode::schema::config::flag_resolve::Source;
using lazycode::schema::config::flag_resolve::State;

namespace {

experimental::Info experimentalFlags(std::map<std::string, std::optional<bool>> flags = {}) {
  experimental::Info out;
  out.flags = std::move(flags);
  return out;
}

experimental::Info allFlags(std::optional<bool> value) {
  experimental::Info out;
  out.all_flags = value;
  return out;
}

Entry document(std::optional<experimental::Info> experimental = std::nullopt) {
  Info info;
  if (experimental) info.experimental = *experimental;
  return Document{std::nullopt, info};
}

// Build defaults and both wildcards leave opt-in flags off.
std::map<std::string, State> every(State state, State local = {false, Source::default_}) {
  std::map<std::string, State> out;
  for (const auto &[key, description] : flag::registry()) {
    (void)description;
    out.emplace(key, state);
  }
  out.insert_or_assign("todo", State{false, Source::default_});
  out.insert_or_assign("model_speeds", State{false, Source::default_});
  out.insert_or_assign("opencode_api", local);
  return out;
}

State flagAt(const std::map<std::string, State> &flags, const std::string &key) { return flags.at(key); }

}  // namespace

TEST_CASE("applies build defaults", "[flag-resolve]") {
  for (const auto &[channel, enabled] :
       std::vector<std::pair<std::string, bool>>{{"local", true}, {"dev", true}, {"latest", false}, {"unknown", false}}) {
    const auto flags = resolve(Input{{}, channel, std::nullopt});
    REQUIRE(flags == every(State{enabled, Source::default_}, State{enabled, Source::default_}));
  }
}

TEST_CASE("opt-in flags are on only when named in OPENCODE_FLAGS or experimental", "[flag-resolve]") {
  for (const char *rawKey : {"todo", "model_speeds"}) {
    const std::string key = rawKey;
    REQUIRE(flagAt(resolve(Input{{}, "dev", "all"}), key) == State{false, Source::default_});
    REQUIRE(flagAt(resolve(Input{{}, "latest", key}), key) == State{true, Source::env});
    REQUIRE(flagAt(resolve(Input{{document(experimentalFlags({{key, true}}))}, "latest", std::nullopt}), key) ==
            State{true, Source::config});
  }
}

TEST_CASE("opencode_api defaults to on in local and dev builds and stays unavailable in releases",
          "[flag-resolve]") {
  const auto flagOf = [](const std::string &channel, std::optional<std::string> overrides = std::nullopt,
                         std::optional<experimental::Info> experimental = std::nullopt) {
    std::vector<Entry> entries;
    if (experimental) entries.push_back(document(*experimental));
    return flagAt(resolve(Input{std::move(entries), channel, std::move(overrides)}), "opencode_api");
  };
  REQUIRE(flagOf("local") == State{true, Source::default_});
  REQUIRE(flagOf("dev") == State{true, Source::default_});
  REQUIRE(flagOf("dev", "all") == State{true, Source::env});
  REQUIRE(flagOf("dev", "-opencode_api") == State{false, Source::env});
  REQUIRE(flagOf("dev", std::nullopt, experimentalFlags({{"opencode_api", false}})) ==
          State{false, Source::config});
  for (const char *rawChannel : {"beta", "latest", "my-branch", "unknown"}) {
    const std::string channel = rawChannel;
    REQUIRE(flagOf(channel) == State{false, Source::default_});
    REQUIRE(flagOf(channel, "opencode_api") == State{false, Source::default_});
    REQUIRE(flagOf(channel, std::nullopt, experimentalFlags({{"opencode_api", true}})) ==
            State{false, Source::default_});
  }
}

TEST_CASE("default-on flags follow overrides and wildcards", "[flag-resolve]") {
  for (const char *rawKey :
       {"full_codemode", "codemode_repl", "sqlite_fts", "mcp_apps", "subagent_join"}) {
    const std::string key = rawKey;
    REQUIRE(flagAt(resolve(Input{{}, "local", std::nullopt}), key) == State{true, Source::default_});
    REQUIRE(flagAt(resolve(Input{{}, "dev", std::nullopt}), key) == State{true, Source::default_});
    REQUIRE(flagAt(resolve(Input{{}, "latest", std::nullopt}), key) == State{false, Source::default_});
    REQUIRE(flagAt(resolve(Input{{}, "latest", key}), key) == State{true, Source::env});
    REQUIRE(flagAt(resolve(Input{{document(experimentalFlags({{key, true}}))}, "latest", std::nullopt}), key) ==
            State{true, Source::config});
    REQUIRE(flagAt(resolve(Input{{document(experimentalFlags({{key, false}}))}, "dev", std::nullopt}), key) ==
            State{false, Source::config});
    REQUIRE(flagAt(resolve(Input{{}, "dev", "-" + key}), key) == State{false, Source::env});
    REQUIRE(flagAt(resolve(Input{{document(experimentalFlags({{key, false}}))}, "latest", "all"}), key) ==
            State{true, Source::env});
    REQUIRE(flagAt(resolve(Input{{document(allFlags(true))}, "latest", std::nullopt}), key) ==
            State{true, Source::config});
  }
}

TEST_CASE("config overrides the default and OPENCODE_FLAGS overrides config", "[flag-resolve]") {
  const std::vector<Entry> entries = {
      document(experimentalFlags({{"full_codemode", true}, {"machines", false}}))};
  const auto flags = resolve(Input{entries, "dev", " media_blob , -full_codemode,unknown_flag"});
  REQUIRE(flagAt(flags, "full_codemode") == State{false, Source::env});
  REQUIRE(flagAt(flags, "machines") == State{false, Source::config});
  REQUIRE(flagAt(flags, "media_blob") == State{true, Source::env});
  REQUIRE(flagAt(flags, "artifacts") == State{true, Source::default_});
}

TEST_CASE("reads experimental from the highest-priority document that sets it, as before", "[flag-resolve]") {
  experimental::Info depth;
  depth.subagent_depth = 2;
  const std::vector<Entry> entries = {
      document(experimentalFlags({{"full_codemode", true}})), document(depth), document()};
  const auto flags = resolve(Input{entries, "latest", std::nullopt});
  REQUIRE(flagAt(flags, "full_codemode").enabled == false);
  REQUIRE(flagAt(flags, "full_codemode").source == Source::default_);
}

TEST_CASE("OPENCODE_FLAGS=all turns every flag on, and a -key in the same list still wins", "[flag-resolve]") {
  const std::vector<Entry> entries = {document(experimentalFlags({{"media_blob", false}}))};
  REQUIRE(resolve(Input{entries, "latest", "all"}) == every(State{true, Source::env}));

  auto expected = every(State{true, Source::env});
  expected.insert_or_assign("media_blob", State{false, Source::env});
  REQUIRE(resolve(Input{{}, "latest", " -media_blob , all, "}) == expected);

  REQUIRE(resolve(Input{entries, "latest", "-all"}) == resolve(Input{entries, "latest", std::nullopt}));
}

TEST_CASE("experimental.all_flags turns every flag on below OPENCODE_FLAGS and below a per-flag setting",
          "[flag-resolve]") {
  auto experimental = experimentalFlags({{"media_blob", false}});
  experimental.all_flags = true;
  const std::vector<Entry> entries = {document(experimental)};
  auto expected = every(State{true, Source::config});
  expected.insert_or_assign("media_blob", State{false, Source::config});
  expected.insert_or_assign("artifacts", State{false, Source::env});
  REQUIRE(resolve(Input{entries, "latest", "-artifacts"}) == expected);
}

TEST_CASE("experimental.all_flags: false is not a kill switch, and all_flags in OPENCODE_FLAGS does nothing",
          "[flag-resolve]") {
  REQUIRE(resolve(Input{{document(allFlags(false))}, "dev", std::nullopt}) ==
          every(State{true, Source::default_}, State{true, Source::default_}));
  REQUIRE(resolve(Input{{}, "latest", "all_flags"}) == resolve(Input{{}, "latest", std::nullopt}));
}

TEST_CASE("a global all_flags survives a project experimental block, and a project all_flags: false stops it",
          "[flag-resolve]") {
  auto project = experimentalFlags({{"full_codemode", false}});
  project.subagent_depth = 2;
  const Entry global = document(allFlags(true));

  auto expected = every(State{true, Source::config});
  expected.insert_or_assign("full_codemode", State{false, Source::config});
  REQUIRE(resolve(Input{{global, document(project)}, "latest", std::nullopt}) == expected);

  REQUIRE(resolve(Input{{global, document(allFlags(false))}, "latest", std::nullopt}) ==
          every(State{false, Source::default_}));
}
