#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <functional>
#include <memory>
#include <string>
#include <typeindex>
#include <vector>

#include "util/layer_node.hpp"

using namespace lazycode::util;
using Catch::Matchers::ContainsSubstring;
using layer_node::Context;
using layer_node::Graph;
using layer_node::Layer;

namespace {

struct ChildValue {
  std::string value;
};
struct ChildOther {
  std::string value;
};
struct ChildLocal {
  std::string value;
};

Layer makeLayer(std::function<void(Context &)> build) {
  Layer layer;
  layer.build = std::move(build);
  return layer;
}

std::string serviceName(std::type_index service) { return std::string(service.name()); }

std::vector<std::string> names(const std::vector<Graph> &graphs) {
  std::vector<std::string> out;
  for (const auto &graph : graphs) out.push_back(graph.name());
  return out;
}

struct Tagged {
  layer_node::Tags tags = layer_node::tags({{"location", {"global"}}, {"global", {}}});
  layer_node::Tag shared = tags.values.at("global");

  Graph global(const layer_node::ProviderInput &input) const { return tags.make("global", input); }
  Graph location(const layer_node::ProviderInput &input) const { return tags.make("location", input); }
};

struct Counts {
  int value = 0;
  int other = 0;
  int local = 0;
};

struct Counted {
  std::shared_ptr<Counts> counts = std::make_shared<Counts>();
  Graph value;
  Graph other;
  Graph local;
};

Counted counted(const Tagged &tagged) {
  Counted out;
  auto counts = out.counts;
  layer_node::ProviderInput valueInput;
  valueInput.service = typeid(ChildValue);
  valueInput.layer = makeLayer([counts](Context &context) {
    const int next = ++counts->value;
    context.set(std::make_shared<ChildValue>(ChildValue{"value-" + std::to_string(next)}));
  });
  out.value = tagged.global(valueInput);

  layer_node::ProviderInput otherInput;
  otherInput.service = typeid(ChildOther);
  otherInput.layer = makeLayer([counts](Context &context) {
    const int next = ++counts->other;
    auto value = context.get<ChildValue>();
    context.set(std::make_shared<ChildOther>(ChildOther{"other-" + std::to_string(next) + " of " + value->value}));
  });
  otherInput.deps = {out.value};
  out.other = tagged.global(otherInput);

  layer_node::ProviderInput localInput;
  localInput.service = typeid(ChildLocal);
  localInput.layer = makeLayer([counts](Context &context) {
    const int next = ++counts->local;
    auto value = context.get<ChildValue>();
    context.set(std::make_shared<ChildLocal>(ChildLocal{"local-" + std::to_string(next) + " of " + value->value}));
  });
  localInput.deps = {out.value};
  out.local = tagged.location(localInput);
  return out;
}

}  // namespace

TEST_CASE("collects every reachable tagged node including transitive dependencies, after replacements",
          "[layer-node-child]") {
  const Tagged tagged;
  const Counted graph = counted(tagged);

  layer_node::ProviderInput replacementInput;
  replacementInput.service = typeid(ChildLocal);
  replacementInput.layer = makeLayer([](Context &context) {
    auto other = context.get<ChildOther>();
    context.set(std::make_shared<ChildLocal>(ChildLocal{other->value}));
  });
  replacementInput.deps = {graph.other};
  const Graph replacement = tagged.location(replacementInput);

  REQUIRE(names(layer_node::tagged(layer_node::group({graph.local}), tagged.shared)) ==
          std::vector<std::string>{serviceName(typeid(ChildValue))});
  REQUIRE(names(layer_node::tagged(layer_node::group({graph.local, layer_node::group({graph.local})}), tagged.shared,
                                  {layer_node::replace(graph.local, replacement)})) ==
          std::vector<std::string>{serviceName(typeid(ChildOther)), serviceName(typeid(ChildValue))});
}

TEST_CASE("reads globals from the host context and builds locals fresh for every child", "[layer-node-child]") {
  const Tagged tagged;
  const Counted graph = counted(tagged);
  Context hostContext;
  layer_node::compile(layer_node::group({graph.value})).build(hostContext);
  REQUIRE(graph.counts->value == 1);
  REQUIRE(graph.counts->other == 0);
  REQUIRE(graph.counts->local == 0);

  const Layer child = layer_node::compileChild(
      layer_node::group({graph.local, graph.value}),
      layer_node::ChildOptions{.host = layer_node::Host{.tag = tagged.shared, .context = hostContext}});

  Context first;
  child.build(first);
  Context second;
  child.build(second);
  REQUIRE(first.get<ChildValue>() == hostContext.get<ChildValue>());
  REQUIRE(first.get<ChildLocal>()->value == "local-1 of value-1");
  REQUIRE(second.get<ChildLocal>()->value == "local-2 of value-1");
  REQUIRE(graph.counts->value == 1);
  REQUIRE(graph.counts->other == 0);
  REQUIRE(graph.counts->local == 2);
}

TEST_CASE("exposes transitive globals built on the host to child-only replacements", "[layer-node-child]") {
  const Tagged tagged;
  const Counted graph = counted(tagged);

  layer_node::ProviderInput localViaOtherInput;
  localViaOtherInput.service = typeid(ChildLocal);
  localViaOtherInput.layer = makeLayer([](Context &context) {
    auto other = context.get<ChildOther>();
    context.set(std::make_shared<ChildLocal>(ChildLocal{other->value}));
  });
  localViaOtherInput.deps = {graph.other};
  const Graph localViaOther = tagged.location(localViaOtherInput);

  Context hostContext;
  layer_node::compile(layer_node::group(layer_node::tagged(localViaOther, tagged.shared))).build(hostContext);

  Context childContext;
  layer_node::compileChild(
      localViaOther,
      layer_node::ChildOptions{.host = layer_node::Host{.tag = tagged.shared, .context = hostContext},
                               .replacements = {layer_node::replace(localViaOther, graph.local)}})
      .build(childContext);
  REQUIRE(childContext.get<ChildLocal>()->value == "local-1 of value-1");
  REQUIRE(graph.counts->value == 1);
  REQUIRE(graph.counts->other == 1);
  REQUIRE(graph.counts->local == 1);
}

TEST_CASE("fails loudly when the host context lacks a global the child reaches", "[layer-node-child]") {
  const Tagged tagged;
  const Counted graph = counted(tagged);
  Context context;
  REQUIRE_THROWS_WITH(
      layer_node::compileChild(graph.local,
                               layer_node::ChildOptions{.host = layer_node::Host{.tag = tagged.shared,
                                                                                 .context = Context{}}})
          .build(context),
      ContainsSubstring("Host context is missing " + serviceName(typeid(ChildValue))));
}

TEST_CASE("rejects a child replacement of a global node", "[layer-node-child]") {
  const Tagged tagged;
  const Counted graph = counted(tagged);
  const Layer replacement = makeLayer([](Context &context) {
    context.set(std::make_shared<ChildValue>(ChildValue{"child"}));
  });
  REQUIRE_THROWS_WITH(
      layer_node::compileChild(graph.local,
                               layer_node::ChildOptions{
                                   .host = layer_node::Host{.tag = tagged.shared, .context = Context{}},
                                   .replacements = {layer_node::replace(graph.value, replacement)}}),
      ContainsSubstring("Cannot replace " + serviceName(typeid(ChildValue)) + " in a child graph"));
}

TEST_CASE("applies the host's local replacements and skips the global ones it already built", "[layer-node-child]") {
  const Tagged tagged;
  const Counted graph = counted(tagged);
  const Layer hostValue = makeLayer([](Context &context) {
    context.set(std::make_shared<ChildValue>(ChildValue{"host"}));
  });

  layer_node::ProviderInput replacedLocalInput;
  replacedLocalInput.service = typeid(ChildLocal);
  replacedLocalInput.layer = makeLayer([](Context &context) {
    auto value = context.get<ChildValue>();
    context.set(std::make_shared<ChildLocal>(ChildLocal{"replaced of " + value->value}));
  });
  replacedLocalInput.deps = {graph.value};
  const Graph replacedLocal = tagged.location(replacedLocalInput);

  const layer_node::Replacements inherited = {layer_node::replace(graph.value, hostValue),
                                              layer_node::replace(graph.local, replacedLocal)};
  Context hostContext;
  layer_node::compile(graph.value, layer_node::CompileOptions{.replacements = inherited}).build(hostContext);

  Context childContext;
  layer_node::compileChild(graph.local,
                           layer_node::ChildOptions{
                               .host = layer_node::Host{.tag = tagged.shared,
                                                        .context = hostContext,
                                                        .replacements = inherited}})
      .build(childContext);
  REQUIRE(childContext.get<ChildLocal>()->value == "replaced of host");
  REQUIRE(graph.counts->value == 0);
  REQUIRE(graph.counts->other == 0);
  REQUIRE(graph.counts->local == 0);
}
