#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/flag_store.hpp"

using namespace lazycode::schema::config;
using lazycode::schema::config::flag_resolve::Source;
using lazycode::schema::config::flag_resolve::State;
using lazycode::schema::config::flag_store::Store;

namespace {

Entry document(std::map<std::string, std::optional<bool>> flags = {},
               std::optional<int64_t> subagent_depth = std::nullopt) {
  experimental::Info experimental;
  experimental.flags = std::move(flags);
  experimental.subagent_depth = subagent_depth;
  Info info;
  info.experimental = std::move(experimental);
  return Document{std::nullopt, std::move(info)};
}

}  // namespace

TEST_CASE("publishes only enabled-state flips, batching keys and refreshing sources on no-op edits", "[flag-store]") {
  const std::vector<Entry> initial = {document({{"artifacts", true}})};
  std::vector<std::vector<std::string>> changes;
  Store store("latest", "media_blob", initial,
              [&](const std::vector<std::string> &keys) { changes.push_back(keys); });

  CHECK(store.current().at("artifacts").enabled == true);
  CHECK(store.current().at("media_blob") == State{true, Source::env});
  CHECK(store.current().at("full_codemode") == State{false, Source::default_});

  const std::vector<Entry> edited = {document({{"artifacts", true}, {"full_codemode", false}}, 2)};
  CHECK(store.refresh(edited).empty());
  CHECK(changes.empty());
  CHECK(store.current().at("full_codemode") == State{false, Source::config});
  CHECK(store.current().at("artifacts") == State{true, Source::config});

  const std::vector<Entry> flipped = {document({{"artifacts", false}, {"full_codemode", true}})};
  const std::vector<std::string> batch = store.refresh(flipped);
  REQUIRE(batch == std::vector<std::string>{"artifacts", "full_codemode"});
  REQUIRE(changes.size() == 1);
  CHECK(changes[0] == batch);
  CHECK(store.current().at("artifacts").enabled == false);
  CHECK(store.current().at("full_codemode").enabled == true);

  CHECK(store.refresh(flipped).empty());
  CHECK(changes.size() == 1);
}

TEST_CASE("reads the Config, channel and OPENCODE_FLAGS in scope and follows config updates", "[flag-store]") {
  const std::vector<Entry> initial = {document({{"artifacts", true}})};
  Store store("latest", "media_blob", initial);

  CHECK(store.enabled("artifacts", initial) == true);
  CHECK(store.enabled("media_blob", initial) == true);
  CHECK(store.enabled("full_codemode", initial) == false);
  CHECK(store.all(initial).at("media_blob") == State{true, Source::env});
  CHECK(store.all(initial).at("artifacts") == State{true, Source::config});
  CHECK_THROWS_AS(store.enabled("missing", initial), std::out_of_range);

  const std::vector<Entry> updated = {document({{"artifacts", false}, {"full_codemode", true}})};
  store.refresh(updated);
  CHECK(store.enabled("artifacts", updated) == false);
  CHECK(store.enabled("full_codemode", updated) == true);
}
