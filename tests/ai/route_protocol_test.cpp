#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/route/protocol.hpp"
#include "support/awaitable.hpp"

namespace {

namespace ais = lazycode::ai::schema;
namespace proto = lazycode::ai::route::protocol;
using Json = lazycode::schema::Json;

struct FakeModel {};

using Request = ais::LLMRequest<FakeModel>;
using Protocol = proto::Protocol<Json, std::string, Json, int, Request>;
using BodyEffect = proto::Effect<Json>;

ais::ToolEntry namespaceEntry(std::string name, std::vector<ais::ToolEntry> tools) {
  auto toolNamespace = std::make_shared<ais::ToolNamespace>();
  toolNamespace->name = std::move(name);
  toolNamespace->tools = std::move(tools);
  return ais::ToolEntry{std::move(toolNamespace)};
}

ais::ToolEntry definition(std::string name) {
  ais::ToolDefinition tool;
  tool.name = std::move(name);
  return ais::ToolEntry{std::move(tool)};
}

Request namespacedRequest() {
  Request request;
  request.tools = {namespaceEntry("crm", {definition("lookup")})};
  return request;
}

Protocol baseProtocol(std::shared_ptr<Request> seen) {
  Protocol protocol;
  protocol.id = "test";
  protocol.body.from = [seen](const Request &request) -> BodyEffect {
    *seen = request;
    co_return lazycode::Result<Json, ais::AIError>::ok(Json::object());
  };
  protocol.stream.initial = [](const Request &) { return 0; };
  protocol.stream.step = [](int state, const Json &) {
    return [](int next) -> proto::Effect<std::pair<int, std::vector<ais::StreamEvent>>> {
      co_return lazycode::Result<std::pair<int, std::vector<ais::StreamEvent>>, ais::AIError>::ok({next, {}});
    }(state);
  };
  return protocol;
}

}  // namespace

TEST_CASE("make flattens the request for protocols without native namespaces", "[route-protocol]") {
  auto seen = std::make_shared<Request>();
  const auto made = proto::make(baseProtocol(seen));
  const auto outcome = runAwaitable(made.body.from(namespacedRequest()));
  REQUIRE(outcome);
  REQUIRE(seen->tools.size() == 1);
  REQUIRE(std::get<ais::ToolDefinition>(seen->tools[0]).name == "crm_lookup");
  // The raw builder stays available for derivation.
  REQUIRE(made.body.raw);
}

TEST_CASE("make leaves native-namespace protocols alone", "[route-protocol]") {
  auto seen = std::make_shared<Request>();
  Protocol input = baseProtocol(seen);
  input.namespaces = true;
  const auto made = proto::make(input);
  REQUIRE(!made.body.raw);
  const auto outcome = runAwaitable(made.body.from(namespacedRequest()));
  REQUIRE(outcome);
  REQUIRE(std::holds_alternative<std::shared_ptr<ais::ToolNamespace>>(seen->tools[0]));
}

TEST_CASE("extend derives id, native keys and stream while flattening at most once", "[route-protocol]") {
  auto inner = std::make_shared<Request>();
  auto patched = std::make_shared<Request>();
  auto based = std::make_shared<int>(0);
  Protocol base = baseProtocol(inner);
  base.nativeKeys = {"a"};
  const auto made = proto::make(base);

  proto::ExtendPatch<Json, std::string, Json, int, Request> patch;
  patch.id = "derived";
  patch.nativeKeys = {"b"};
  patch.from = [patched, based, inner](const Request &request,
                                      const std::function<BodyEffect(const Request &)> &from) -> BodyEffect {
    *patched = request;
    // The base builder is the raw one: it is not wrapped in flattening again.
    auto outcome = co_await from(request);
    ++*based;
    co_return outcome;
  };
  proto::ProtocolStream<std::string, Json, int, Request> stream;
  stream.initial = [](const Request &) { return 7; };
  stream.step = [](int state, const Json &) {
    return [](int next) -> proto::Effect<std::pair<int, std::vector<ais::StreamEvent>>> {
      co_return lazycode::Result<std::pair<int, std::vector<ais::StreamEvent>>, ais::AIError>::ok({next, {}});
    }(state);
  };
  patch.stream = stream;

  const auto derived = proto::extend(made, patch);
  REQUIRE(derived.id == "derived");
  REQUIRE(derived.nativeKeys == std::vector<std::string>{"a", "b"});
  REQUIRE(derived.stream.initial(namespacedRequest()) == 7);

  const auto outcome = runAwaitable(derived.body.from(namespacedRequest()));
  REQUIRE(outcome);
  // `from` sees the flattened request; the raw base sees exactly what it gave.
  REQUIRE(std::get<ais::ToolDefinition>(patched->tools[0]).name == "crm_lookup");
  REQUIRE(std::get<ais::ToolDefinition>(inner->tools[0]).name == "crm_lookup");
  REQUIRE(*based == 1);
}

TEST_CASE("withNative merges unknown native keys under a field", "[route-protocol]") {
  Protocol protocol;
  protocol.nativeKeys = {"known"};
  Request request;
  request.native = Json{{"known", 1}, {"extra", 2}};

  REQUIRE(proto::withNative(protocol, request, Json{{"mapped", 3}}) == Json{{"mapped", 3}, {"extra", 2}});
  // A field the body mapped wins a collision.
  REQUIRE(proto::withNative(protocol, request, Json{{"extra", 9}}) == Json{{"extra", 9}});
  REQUIRE(proto::withNative(protocol, request, Json{{"mapped", 3}}).contains("known") == false);

  protocol.nativeField = "options";
  REQUIRE(proto::withNative(protocol, request, Json{{"mapped", 3}}) ==
          Json{{"mapped", 3}, {"options", {{"extra", 2}}}});
  REQUIRE(proto::withNative(protocol, request, Json{{"options", {{"extra", 9}}}}) ==
          Json{{"options", {{"extra", 9}}}});
}

TEST_CASE("jsonEvent decodes JSON text with AI errors on failure", "[route-protocol]") {
  const auto decode = proto::jsonEvent<ais::TextPart>("test");
  const auto valid = decode(R"({"type":"text","text":"hi"})");
  REQUIRE(valid);
  REQUIRE(valid.value().text == "hi");

  const auto invalidJson = decode("not-json");
  REQUIRE(!invalidJson);
  REQUIRE(ais::tag(invalidJson.error().reason) == "InvalidOutput");

  const auto invalidShape = decode(R"({"type":"text","text":1})");
  REQUIRE(!invalidShape);
  REQUIRE(ais::tag(invalidShape.error().reason) == "InvalidOutput");
}
