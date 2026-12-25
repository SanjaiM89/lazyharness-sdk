#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/plugin_instance_store.hpp"

using lazycode::schema::plugin::Builtin;
using lazycode::schema::plugin::Features;
using lazycode::schema::plugin::GuiBundle;
using lazycode::schema::plugin::Local;
using lazycode::schema::plugin::Sdk;
using lazycode::schema::plugin::Source;
using lazycode::schema::plugin_generation::Generation;
using lazycode::schema::plugin_instance_store::List;
using lazycode::schema::plugin_instance_store::bound;

namespace {

Generation plugin(std::string id, std::string revision = "", std::optional<Source> source = std::nullopt) {
  Generation generation;
  generation.id = std::move(id);
  generation.revision = std::move(revision);
  generation.source = std::move(source);
  return generation;
}

}  // namespace

TEST_CASE("InstancePlugins bound stamps the instance revision and SDK source", "[plugin-instance]") {
  const auto store = bound({});
  CHECK(store.all().empty());

  Features features;
  features.server = true;
  features.gui = true;
  GuiBundle gui;
  gui.directory = "/plugins/demo";
  gui.manifest = "/plugins/demo/plugin.toml";
  gui.revision = "abc";
  gui.options = {{"enabled", true}};

  Generation first = plugin("alpha", "old", Source{Local{"./alpha"}});
  first.features = features;
  first.gui = gui;
  Generation second = plugin("beta");

  const auto boundStore = bound({first, second});
  const List &all = boundStore.all();
  REQUIRE(all.size() == 2);

  const Generation &a = all.at(0);
  CHECK(a.id == "alpha");
  CHECK(a.revision == "instance");
  REQUIRE(a.source.has_value());
  CHECK(std::holds_alternative<Sdk>(*a.source));
  REQUIRE(a.features.has_value());
  CHECK(*a.features == features);
  REQUIRE(a.gui.has_value());
  CHECK(*a.gui == gui);

  const Generation &b = all.at(1);
  CHECK(b.id == "beta");
  CHECK(b.revision == "instance");
  REQUIRE(b.source.has_value());
  CHECK(std::holds_alternative<Sdk>(*b.source));
  CHECK_FALSE(b.features.has_value());
  CHECK_FALSE(b.gui.has_value());

  // The input list is not mutated.
  CHECK(first.revision == "old");
  REQUIRE(first.source.has_value());
  CHECK(std::holds_alternative<Local>(*first.source));
}

TEST_CASE("InstancePlugins bound rejects duplicate plugin ids", "[plugin-instance]") {
  REQUIRE_THROWS_WITH(bound({plugin("alpha"), plugin("beta"), plugin("alpha")}),
                      "duplicate instance plugin ids: alpha");
  REQUIRE_THROWS_WITH(bound({plugin("alpha"), plugin("alpha"), plugin("beta"), plugin("beta")}),
                      "duplicate instance plugin ids: alpha, beta");
  REQUIRE_THROWS_WITH(bound({plugin("alpha"), plugin("beta"), plugin("alpha"), plugin("alpha")}),
                      "duplicate instance plugin ids: alpha, alpha");
  REQUIRE_THROWS_WITH(bound({plugin("same"), plugin("same"), plugin("same")}),
                      "duplicate instance plugin ids: same, same");
}
