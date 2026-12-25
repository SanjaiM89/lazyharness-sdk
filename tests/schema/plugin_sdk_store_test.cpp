#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "schema/plugin_sdk_store.hpp"

using lazycode::schema::event::Durability;
using lazycode::schema::plugin::Features;
using lazycode::schema::plugin::Local;
using lazycode::schema::plugin::Sdk;
using lazycode::schema::plugin::Source;
using lazycode::schema::plugin_generation::Generation;
using lazycode::schema::plugin_sdk_store::Store;

namespace {

Generation plugin(std::string id, std::string revision = "", std::optional<Source> source = std::nullopt) {
  Generation generation;
  generation.id = std::move(id);
  generation.revision = std::move(revision);
  generation.source = std::move(source);
  return generation;
}

}  // namespace

TEST_CASE("SdkPlugins Updated is an ephemeral sdk.plugin.updated event", "[plugin-sdk]") {
  const auto &updated = lazycode::schema::plugin_sdk_store::Updated();
  CHECK(updated.type() == "sdk.plugin.updated");
  CHECK(updated.durability() == Durability::ephemeral);
  CHECK_FALSE(updated.isDurable());
}

TEST_CASE("SdkPlugins store registers generations with revisions and publishes updates", "[plugin-sdk]") {
  std::vector<std::string> seen;
  Store store([&]() {
    const auto list = store.all();
    std::string snapshot;
    for (const auto &generation : list) snapshot += generation.id + "@" + generation.revision + ";";
    seen.push_back(snapshot);
  });

  CHECK(store.all().empty());

  Features features;
  features.server = true;
  Generation first = plugin("alpha", "instance", Source{Local{"./alpha"}});
  first.features = features;
  store.registerPlugin(first);

  auto all = store.all();
  REQUIRE(all.size() == 1);
  CHECK(all[0].id == "alpha");
  CHECK(all[0].revision == "1");
  REQUIRE(all[0].source.has_value());
  CHECK(std::holds_alternative<Sdk>(*all[0].source));
  REQUIRE(all[0].features.has_value());
  CHECK(*all[0].features == features);

  // Registration does not mutate the caller's generation.
  CHECK(first.revision == "instance");
  REQUIRE(first.source.has_value());
  CHECK(std::holds_alternative<Local>(*first.source));

  store.registerPlugin(plugin("beta"));
  store.registerPlugin(plugin("gamma"));

  // Re-registering an existing ID replaces it in place and bumps its revision.
  Generation replacement = plugin("alpha", "", Source{Local{"./new"}});
  replacement.features = Features{true, false, false, false};
  store.registerPlugin(replacement);

  all = store.all();
  REQUIRE(all.size() == 3);
  CHECK(all[0].id == "alpha");
  CHECK(all[0].revision == "4");
  REQUIRE(all[0].source.has_value());
  CHECK(std::holds_alternative<Sdk>(*all[0].source));
  REQUIRE(all[0].features.has_value());
  CHECK(all[0].features->server);
  CHECK_FALSE(all[0].features->tui);
  CHECK(all[1].id == "beta");
  CHECK(all[1].revision == "2");
  CHECK(all[2].id == "gamma");
  CHECK(all[2].revision == "3");
  CHECK_FALSE(all[1].features.has_value());

  REQUIRE(seen.size() == 4);
  CHECK(seen[0] == "alpha@1;");
  CHECK(seen[1] == "alpha@1;beta@2;");
  CHECK(seen[2] == "alpha@1;beta@2;gamma@3;");
  CHECK(seen[3] == "alpha@4;beta@2;gamma@3;");
}

TEST_CASE("SdkPlugins store keeps the registration on publish failure", "[plugin-sdk]") {
  Store store([]() { throw std::runtime_error("publish failed"); });
  REQUIRE_THROWS_WITH(store.registerPlugin(plugin("alpha")), "publish failed");
  const auto all = store.all();
  REQUIRE(all.size() == 1);
  CHECK(all[0].id == "alpha");
  CHECK(all[0].revision == "1");

  // Default publish is a no-op.
  Store silent;
  silent.registerPlugin(plugin("beta"));
  CHECK(silent.all().size() == 1);
}
