#include <catch2/catch_test_macros.hpp>

#include "simulation/frontend/semantics.hpp"

namespace {

using namespace lazycode::simulation::frontend::semantics;

}  // namespace

TEST_CASE("binds and reads semantic definitions replacing earlier ones", "[simulation][semantics]") {
  Renderable renderable;
  CHECK_FALSE(read(renderable).has_value());

  Definition first;
  first.instance = "permission-1";
  first.role = "option";
  first.label = "Allow once";
  first.selected = false;
  bind([first] { return first; })(renderable);

  auto reader = read(renderable);
  REQUIRE(reader.has_value());
  CHECK((*reader)() == first);

  Definition second;
  second.role = "dialog";
  second.expanded = true;
  bind([second] { return second; })(renderable);
  reader = read(renderable);
  REQUIRE(reader.has_value());
  CHECK((*reader)() == second);

  // Definitions are read on demand, so a bound closure reflects its current state.
  bool enabled = true;
  bind([&enabled] {
    Definition dynamic;
    dynamic.role = "button";
    dynamic.disabled = !enabled;
    return dynamic;
  })(renderable);
  auto dynamicReader = read(renderable);
  REQUIRE(dynamicReader.has_value());
  CHECK((*dynamicReader)().disabled == false);
  enabled = false;
  CHECK((*dynamicReader)().disabled == true);

  // Separate renderables do not share a binding.
  Renderable other;
  CHECK_FALSE(read(other).has_value());
}
