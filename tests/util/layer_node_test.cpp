#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/app_node.hpp"
#include "util/app_node_platform.hpp"
#include "util/layer_node.hpp"

using namespace lazycode::util;
namespace platform = lazycode::platform;
using layer_node::Context;
using layer_node::Graph;
using layer_node::Layer;

namespace {

struct A {
  int value = 0;
};
struct B {
  std::shared_ptr<A> a;
};

Layer makeLayer(std::function<void(Context &)> build) {
  Layer layer;
  layer.build = std::move(build);
  return layer;
}

Graph provider(std::type_index service, std::string name, Layer layer, std::vector<Graph> deps = {},
               std::optional<layer_node::Tag> tag = std::nullopt) {
  layer_node::ProviderInput input;
  input.service = service;
  input.name = std::move(name);
  input.layer = std::move(layer);
  input.deps = std::move(deps);
  return layer_node::make(input, std::move(tag));
}

Graph provideA(int value, std::vector<std::string> *log = nullptr) {
  return provider(std::type_index(typeid(A)), "A", makeLayer([value, log](Context &context) {
    if (log) log->push_back("A");
    context.set(std::make_shared<A>(A{value}));
  }));
}

}  // namespace

TEST_CASE("LayerNode builds dependencies before dependents", "[layer-node]") {
  std::vector<std::string> log;
  const Graph a = provideA(1, &log);
  const Graph b = provider(std::type_index(typeid(B)), "B",
                           makeLayer([&log](Context &context) {
                             log.push_back("B");
                             context.set(std::make_shared<B>(B{context.get<A>()}));
                           }),
                           {a});

  Context context;
  layer_node::compile(layer_node::group({b})).build(context);

  REQUIRE(log == std::vector<std::string>{"A", "B"});
  REQUIRE(context.get<B>() != nullptr);
  REQUIRE(context.get<B>()->a->value == 1);
}

TEST_CASE("LayerNode deduplicates a dependency reached twice", "[layer-node]") {
  int builds = 0;
  const Graph a = provider(std::type_index(typeid(A)), "A", makeLayer([&builds](Context &context) {
                             ++builds;
                             context.set(std::make_shared<A>());
                           }));
  const Graph first = provider(std::type_index(typeid(B)), "first", makeLayer([](Context &) {}), {a});
  const Graph second = provider(std::type_index(typeid(B)), "second", makeLayer([](Context &) {}), {a});

  Context context;
  layer_node::compile(layer_node::group({first, second})).build(context);

  REQUIRE(builds == 1);
}

TEST_CASE("LayerNode replacements substitute a node everywhere", "[layer-node]") {
  const Graph a = provideA(1);
  const Graph b = provider(std::type_index(typeid(B)), "B", makeLayer([](Context &context) {
                             context.set(std::make_shared<B>(B{context.get<A>()}));
                           }),
                           {a});

  Context context;
  layer_node::compile(layer_node::group({b}),
                      {.replacements = {layer_node::replace(a, makeLayer([](Context &context) {
                         context.set(std::make_shared<A>(A{7}));
                       }))}})
      .build(context);

  REQUIRE(context.get<B>()->a->value == 7);
}

TEST_CASE("LayerNode rejects a replacement across tags", "[layer-node]") {
  const Graph global = provider(std::type_index(typeid(A)), "A", makeLayer([](Context &) {}), {}, "global");
  const Graph location = provider(std::type_index(typeid(A)), "A", makeLayer([](Context &) {}), {}, "location");

  REQUIRE_THROWS_AS(layer_node::replace(global, location), std::invalid_argument);
}

TEST_CASE("LayerNode rejects dependency cycles", "[layer-node]") {
  const Graph b = provider(std::type_index(typeid(B)), "B", makeLayer([](Context &) {}));
  const Graph a = provider(std::type_index(typeid(A)), "A", makeLayer([](Context &) {}), {b});
  const Graph replacement = provider(std::type_index(typeid(B)), "B", makeLayer([](Context &) {}), {a});

  Context context;
  REQUIRE_THROWS_AS(layer_node::compile(layer_node::group({a}), {.replacements = {layer_node::replace(b, replacement)}})
                        .build(context),
                    std::runtime_error);
}

TEST_CASE("LayerNode rejects an unbound node", "[layer-node]") {
  const Graph unbound = layer_node::unbound(std::type_index(typeid(A)), "global");
  Context context;
  REQUIRE_THROWS_WITH(layer_node::compile(unbound).build(context), Catch::Matchers::ContainsSubstring("Unbound layer node"));
}

TEST_CASE("LayerNode rejects one layer wired to different dependencies", "[layer-node]") {
  const Layer shared = makeLayer([](Context &) {});
  const Graph first = provider(std::type_index(typeid(A)), "first", shared);
  const Graph second = provider(std::type_index(typeid(B)), "second", shared, {first});

  Context context;
  REQUIRE_THROWS_WITH(layer_node::compile(layer_node::group({first, second})).build(context),
                      Catch::Matchers::ContainsSubstring("wired to different dependencies"));
}

TEST_CASE("LayerNode shared tags are reused across builds", "[layer-node]") {
  int builds = 0;
  const Graph shared = provider(std::type_index(typeid(A)), "A", makeLayer([&builds](Context &context) {
                                  ++builds;
                                  context.set(std::make_shared<A>());
                                }),
                                {}, "global");
  const Layer layer = layer_node::compile(shared, {.shared = "global"});

  Context first;
  layer.build(first);
  Context second;
  layer.build(second);

  REQUIRE(builds == 1);
  REQUIRE(first.get<A>() != nullptr);
  REQUIRE(second.get<A>() != nullptr);
}

TEST_CASE("LayerNode children borrow host services", "[layer-node]") {
  bool built = false;
  const Graph hostNode = provider(std::type_index(typeid(A)), "A",
                                  makeLayer([&built](Context &) { built = true; }), {}, "global");

  layer_node::Host host;
  host.tag = "global";
  host.context.set(std::make_shared<A>(A{3}));

  Context context;
  layer_node::compileChild(hostNode, {.host = host}).build(context);

  REQUIRE_FALSE(built);
  REQUIRE(context.get<A>()->value == 3);
}

TEST_CASE("LayerNode children cannot replace host nodes", "[layer-node]") {
  const Graph hostNode = provider(std::type_index(typeid(A)), "A", makeLayer([](Context &) {}), {}, "global");
  layer_node::Host host;
  host.tag = "global";

  REQUIRE_THROWS_WITH(
      layer_node::compileChild(hostNode, {.host = host,
                                          .replacements = {layer_node::replace(hostNode, makeLayer([](Context &) {}))}}),
      Catch::Matchers::ContainsSubstring("its host builds global nodes"));
}

TEST_CASE("LayerNode tagged lists reachable nodes after replacements", "[layer-node]") {
  const Graph global = provider(std::type_index(typeid(A)), "A", makeLayer([](Context &) {}), {}, "global");
  const Graph child = provider(std::type_index(typeid(B)), "B", makeLayer([](Context &) {}), {global}, "location");

  const auto found = layer_node::tagged(child, "global");
  REQUIRE(found.size() == 1);
  REQUIRE(found[0].name() == "A");

  const auto replaced = layer_node::tagged(child, "global",
                                           {layer_node::replace(global, makeLayer([](Context &) {}))});
  REQUIRE(replaced.size() == 1);
  REQUIRE(replaced[0].definition != global.definition);
}

TEST_CASE("AppNode tags enforce the location and global hierarchy", "[app-node]") {
  const auto &tags = app_node::tags();
  REQUIRE(tags.values.at("global") == "global");
  REQUIRE(tags.values.at("location") == "location");

  const Graph global = app_node::makeGlobalNode(
      layer_node::ProviderInput{.service = std::type_index(typeid(A)),
                                .name = "A",
                                .layer = makeLayer([](Context &) {})});
  REQUIRE(global.tag == std::optional<layer_node::Tag>("global"));

  REQUIRE_THROWS_AS(app_node::makeGlobalNode(layer_node::ProviderInput{
                        .service = std::type_index(typeid(B)),
                        .name = "B",
                        .layer = makeLayer([](Context &) {}),
                        .deps = {provider(std::type_index(typeid(A)), "A", makeLayer([](Context &) {}), {}, "location")}}),
                    std::invalid_argument);
}

TEST_CASE("AppNodePlatform wires the HTTP client over the fetch", "[app-node]") {
  const auto fetch = std::make_shared<app_node_platform::Fetch>(
      [](platform::HttpRequest request, platform::HttpOptions) -> asio::awaitable<lazycode::Result<platform::HttpResponse, std::string>> {
        co_return lazycode::Result<platform::HttpResponse, std::string>::ok(
            platform::HttpResponse{200, {}, request.url});
      });

  Context context;
  context.set(fetch);
  layer_node::compile(app_node_platform::httpClient()).build(context);

  const auto client = context.get<app_node_platform::HttpClient>();
  REQUIRE(client != nullptr);

  asio::io_context loop;
  std::optional<platform::HttpResponse> response;
  asio::co_spawn(
      loop,
      [&]() -> asio::awaitable<void> {
        auto result = co_await client->fetch(platform::HttpRequest{.method = "GET", .url = "https://example.test"},
                                             platform::HttpOptions{});
        if (result) response = result.value();
      },
      asio::detached);
  loop.run();

  REQUIRE(response.has_value());
  REQUIRE(response->status == 200);
  REQUIRE(response->body == "https://example.test");
}

TEST_CASE("AppNodePlatform prefers an explicit fetch", "[app-node-platform]") {
  const app_node_platform::Fetch explicitFetch =
      [](platform::HttpRequest, platform::HttpOptions) -> asio::awaitable<lazycode::Result<platform::HttpResponse, std::string>> {
    co_return lazycode::Result<platform::HttpResponse, std::string>::ok(platform::HttpResponse{201, {}, "explicit"});
  };

  Context context;
  context.set(std::make_shared<app_node_platform::Fetch>(explicitFetch));
  layer_node::Layer layer = app_node_platform::fetchLayer(explicitFetch);
  layer.build(context);

  asio::io_context loop;
  std::optional<platform::HttpResponse> response;
  asio::co_spawn(
      loop,
      [&]() -> asio::awaitable<void> {
        auto result =
            co_await context.get<app_node_platform::Fetch>()->operator()(platform::HttpRequest{}, platform::HttpOptions{});
        if (result) response = result.value();
      },
      asio::detached);
  loop.run();

  REQUIRE(response->status == 201);
}
