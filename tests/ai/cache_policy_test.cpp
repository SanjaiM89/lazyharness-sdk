#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/protocols/anthropic_messages.hpp"
#include "ai/route/client.hpp"
#include "ai/cache_policy.hpp"
#include "ai/model.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "request_eq.hpp"

using lazycode::test::sameRequest;

namespace {

namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace cache_policy = lazycode::ai::cache_policy;
namespace route = lazycode::ai::route;

using Json = lazycode::schema::Json;
using CacheSetting = std::optional<std::variant<bool, schema::Capabilities::Cache>>;

model::Model languageModel(const std::string &id, const std::string &provider, CacheSetting cache) {
  api::LanguageApi value;
  value.name = "chat-completions";
  value.wire = std::make_shared<api::LanguageWire>();
  schema::Capabilities capabilities;
  capabilities.cache = cache;
  model::Model out;
  out.kind = api::Kind::language;
  out.id = id;
  out.provider = provider;
  out.language = model::LanguageFields{.api = value, .capabilities = capabilities};
  return out;
}

// A model whose explicit cache placements are `targets` (unset means
// anywhere), like an Anthropic-style route.
model::Model explicitModel(const std::optional<std::vector<std::string>> &targets = std::nullopt) {
  schema::Capabilities::CacheExplicit explicit_;
  explicit_.targets = targets;
  schema::Capabilities::Cache cache;
  cache.explicit_ = std::variant<bool, schema::Capabilities::CacheExplicit>(explicit_);
  return languageModel("claude-sonnet-4-5", "anthropic", std::variant<bool, schema::Capabilities::Cache>(cache));
}

model::Model implicitModel() {
  schema::Capabilities::Cache cache;
  cache.implicit = std::variant<bool, schema::Capabilities::CacheImplicit>(true);
  return languageModel("gpt-4o-mini", "openai", std::variant<bool, schema::Capabilities::Cache>(cache));
}

route::Request makeRequest(const model::Model &value) {
  route::Request out;
  out.model = value;
  return out;
}

schema::ToolEntry toolDefinition(const std::string &name, std::optional<schema::CacheHint> cache = std::nullopt) {
  schema::ToolDefinition out;
  out.name = name;
  out.description = name;
  out.inputSchema = Json::parse(R"({"type": "object", "properties": {}})");
  out.cache = std::move(cache);
  return out;
}

schema::SystemPart systemPart(const std::string &text, std::optional<schema::CacheHint> cache = std::nullopt) {
  return schema::SystemPart{.text = text, .cache = std::move(cache)};
}

bool toolMarked(const std::vector<schema::ToolEntry> &tools) {
  if (tools.empty()) return false;
  const auto &target = tools.back();
  if (const auto *definition = std::get_if<schema::ToolDefinition>(&target))
    return definition->cache.has_value();
  return toolMarked(std::get<std::shared_ptr<schema::ToolNamespace>>(target)->tools);
}

size_t systemMarked(const std::vector<schema::SystemPart> &system) {
  size_t count = 0;
  for (const auto &part : system)
    if (part.cache) count += 1;
  return count;
}

template <class T>
struct IsVariant : std::false_type {};
template <class... Ts>
struct IsVariant<std::variant<Ts...>> : std::true_type {};

template <class Part>
bool markedPart(const Part &part) {
  if constexpr (IsVariant<Part>::value)
    return std::visit([](const auto &value) { return markedPart(value); }, part);
  else if constexpr (requires { part.cache; })
    return part.cache.has_value();
  else
    return false;
}

template <class Parts>
bool anyMarked(const Parts &parts) {
  for (const auto &part : parts)
    if (markedPart(part)) return true;
  return false;
}

std::vector<size_t> messageMarked(const std::vector<schema::Message> &messages) {
  std::vector<size_t> out;
  for (size_t i = 0; i < messages.size(); ++i) {
    const bool marked = std::visit([](const auto &message) { return anyMarked(message.content); }, messages[i]);
    if (marked) out.push_back(i);
  }
  return out;
}

route::Request placementRequest(const std::optional<schema::CachePolicy> &cache, const model::Model &value) {
  auto request = makeRequest(value);
  request.system = {systemPart("Base agent"), systemPart("Project instructions")};
  request.tools = {toolDefinition("t1")};
  request.messages = {schema::user("first user"), schema::assistant("reply"), schema::user("latest user")};
  request.cache = cache;
  return request;
}

void checkPlacement(const std::optional<schema::CachePolicy> &cache, bool tools, size_t system,
                    const std::vector<size_t> &messages) {
  const auto applied = cache_policy::applyCachePolicy(placementRequest(cache, explicitModel()));
  REQUIRE(toolMarked(applied.tools) == tools);
  REQUIRE(systemMarked(applied.system) == system);
  REQUIRE(messageMarked(applied.messages) == messages);
}

schema::CachePolicy objectPolicy(Json messages = Json(), std::optional<bool> tools = std::nullopt,
                                 std::optional<bool> system = std::nullopt,
                                 std::optional<std::string> ttl = std::nullopt) {
  schema::CachePolicyObject out;
  out.tools = tools;
  out.system = system;
  out.messages = messages.is_null() ? std::nullopt : std::optional<Json>(std::move(messages));
  out.ttl = std::move(ttl);
  return out;
}

}  // namespace

TEST_CASE("undefined cache resolves to 'auto' (the recommended default)", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("You are concise.")};
  request.messages = {schema::user("hi")};
  const auto applied = cache_policy::applyCachePolicy(request);
  // A single system block is both the first and last boundary, so the auto
  // policy deduplicates it and still marks the conversation tail.
  REQUIRE(systemMarked(applied.system) == 1);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{0});
}

TEST_CASE("'auto' marks the last tool, first and last system parts, and final message boundary on Anthropic",
          "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Base agent"), systemPart("Project instructions")};
  request.tools = {toolDefinition("t1")};
  request.messages = {schema::user("first user"), schema::assistant("assistant reply"),
                      schema::user("latest user message")};
  request.cache = std::string("auto");
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(toolMarked(applied.tools));
  REQUIRE(systemMarked(applied.system) == 2);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{2});
}

TEST_CASE("'auto' emits Anthropic cache markers on Vertex", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("You are concise.")};
  request.tools = {toolDefinition("lookup")};
  request.messages = {schema::user("hi")};
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(toolMarked(applied.tools));
  REQUIRE(systemMarked(applied.system) == 1);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{0});
}

TEST_CASE("'auto' emits cache_control markers on DigitalOcean", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("You are concise.")};
  request.tools = {toolDefinition("lookup")};
  request.messages = {schema::user("hi")};
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(toolMarked(applied.tools));
  REQUIRE(systemMarked(applied.system) == 1);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{0});
}

TEST_CASE("Alibaba chat caches the system and conversation tail without marking tools", "[cache-policy]") {
  auto request = makeRequest(explicitModel(std::vector<std::string>{"system", "messages"}));
  request.system = {systemPart("You are concise.")};
  request.tools = {toolDefinition("lookup")};
  request.messages = {schema::user("hi")};
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(!toolMarked(applied.tools));
  REQUIRE(systemMarked(applied.system) == 1);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{0});
}

TEST_CASE("Alibaba chat omits automatic cache markers when cache is none", "[cache-policy]") {
  auto request = makeRequest(explicitModel(std::vector<std::string>{"system", "messages"}));
  request.system = {systemPart("You are concise.")};
  request.messages = {schema::user("hi")};
  request.cache = std::string("none");
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(systemMarked(applied.system) == 0);
  REQUIRE(messageMarked(applied.messages).empty());
}

TEST_CASE("Alibaba chat does not assume non-Qwen models support cache markers", "[cache-policy]") {
  for (const auto &id : {"kimi-k3", "glm-5.2", "deepseek-v4-flash-0731", "MiniMax-M2.5"}) {
    auto request = makeRequest(languageModel(id, "alibaba", std::nullopt));
    request.system = {systemPart("You are concise.")};
    request.messages = {schema::user("hi")};
    const auto applied = cache_policy::applyCachePolicy(request);
    REQUIRE(sameRequest(applied, request));
  }
}

TEST_CASE("'auto' emits Anthropic cache markers on Anthropic-compatible routes", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("You are concise.")};
  request.messages = {schema::user("hi")};
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(systemMarked(applied.system) == 1);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{0});
}

namespace {
void messagesRoute() {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Sys")};
  request.messages = {schema::user("hi")};
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(systemMarked(applied.system) == 1);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{0});
}
}  // namespace

TEST_CASE("'auto' emits cache markers on alibaba-messages", "[cache-policy]") { messagesRoute(); }
TEST_CASE("'auto' emits cache markers on azure-messages", "[cache-policy]") { messagesRoute(); }
TEST_CASE("'auto' emits cache markers on cloudflare-ai-gateway-messages", "[cache-policy]") { messagesRoute(); }
TEST_CASE("'auto' emits cache markers on meta-messages", "[cache-policy]") { messagesRoute(); }
TEST_CASE("'auto' emits cache markers on minimax-messages", "[cache-policy]") { messagesRoute(); }
TEST_CASE("'auto' emits cache markers on moonshot-messages", "[cache-policy]") { messagesRoute(); }
TEST_CASE("'auto' emits cache markers on zai-coding-messages", "[cache-policy]") { messagesRoute(); }

TEST_CASE("'auto' is a no-op on OpenAI (implicit caching protocol)", "[cache-policy]") {
  auto request = makeRequest(implicitModel());
  request.system = {systemPart("Sys")};
  request.messages = {schema::user("hi")};
  request.cache = std::string("auto");
  REQUIRE(sameRequest(cache_policy::applyCachePolicy(request), request));
}

TEST_CASE("'auto' is a no-op on Gemini (out-of-band caching protocol)", "[cache-policy]") {
  auto request = makeRequest(implicitModel());
  request.system = {systemPart("Sys")};
  request.messages = {schema::user("hi")};
  request.cache = std::string("auto");
  REQUIRE(sameRequest(cache_policy::applyCachePolicy(request), request));
}

TEST_CASE("'auto' on Bedrock emits cachePoint markers in the right places", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Base agent"), systemPart("Project instructions")};
  request.tools = {toolDefinition("t1")};
  request.messages = {schema::user("first user"), schema::assistant("reply"), schema::user("latest user")};
  request.cache = std::string("auto");
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(toolMarked(applied.tools));
  REQUIRE(systemMarked(applied.system) == 2);
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{2});
}

TEST_CASE("'none' disables auto placement even when manual hints exist", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Sys")};
  request.tools = {toolDefinition("t1")};
  request.messages = {schema::user("hi")};
  request.cache = std::string("none");
  REQUIRE(sameRequest(cache_policy::applyCachePolicy(request), request));
}

TEST_CASE("granular object form: tools-only marks just tools", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Sys")};
  request.tools = {toolDefinition("t1")};
  request.messages = {schema::user("hi")};
  request.cache = objectPolicy(Json(), true, false, std::nullopt);
  if (auto *object = std::get_if<schema::CachePolicyObject>(&*request.cache)) object->messages = Json(false);
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(toolMarked(applied.tools));
  REQUIRE(systemMarked(applied.system) == 0);
  REQUIRE(messageMarked(applied.messages).empty());
}

TEST_CASE("undefined on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(std::nullopt, true, 2, {2});
}
TEST_CASE("'auto' on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(std::string("auto"), true, 2, {2});
}
TEST_CASE("'none' on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(std::string("none"), false, 0, {});
}
TEST_CASE("{ ttl } on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), std::nullopt, std::nullopt, std::string("1h")), true, 2, {2});
}
TEST_CASE("{ tools: false } on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), false), false, 2, {2});
}
TEST_CASE("{ system: false } on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), std::nullopt, false), true, 0, {2});
}
TEST_CASE("{ messages: false } on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(false)), true, 2, {});
}
TEST_CASE("{ tools: false, system: false } on Anthropic keeps automatic placements for omitted keys",
          "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), false, false), false, 0, {2});
}
TEST_CASE("a full explicit object on Anthropic keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json("latest-assistant"), false, true, std::string("1h")), false, 2, {1});
}

// The Bedrock lowering differs from Anthropic's (`cachePoint` instead of
// `cache_control`), but placement is the same request-level policy.
TEST_CASE("undefined on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(std::nullopt, true, 2, {2});
}
TEST_CASE("'auto' on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(std::string("auto"), true, 2, {2});
}
TEST_CASE("'none' on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(std::string("none"), false, 0, {});
}
TEST_CASE("{ ttl } on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), std::nullopt, std::nullopt, std::string("1h")), true, 2, {2});
}
TEST_CASE("{ tools: false } on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), false), false, 2, {2});
}
TEST_CASE("{ system: false } on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), std::nullopt, false), true, 0, {2});
}
TEST_CASE("{ messages: false } on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json(false)), true, 2, {});
}
TEST_CASE("{ tools: false, system: false } on Bedrock keeps automatic placements for omitted keys",
          "[cache-policy]") {
  checkPlacement(objectPolicy(Json(), false, false), false, 0, {2});
}
TEST_CASE("a full explicit object on Bedrock keeps automatic placements for omitted keys", "[cache-policy]") {
  checkPlacement(objectPolicy(Json("latest-assistant"), false, true, std::string("1h")), false, 2, {1});
}

TEST_CASE("auto policy preserves manual CacheHints on other parts", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("first system", schema::CacheHint{.type = "ephemeral", .ttl = std::string("1h")}),
                    systemPart("last system")};
  request.messages = {schema::user("hi")};
  request.cache = std::string("auto");
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(applied.system[0].cache == std::optional<schema::CacheHint>(
                                       schema::CacheHint{.type = "ephemeral", .ttl = std::string("1h")}));
  REQUIRE(applied.system[1].cache == std::optional<schema::CacheHint>(schema::CacheHint{.type = "ephemeral"}));
  REQUIRE(messageMarked(applied.messages) == std::vector<size_t>{0});
}

TEST_CASE("auto policy stays within the four-breakpoint cap when preserving manual hints", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Base agent"),
                    systemPart("Manual context", schema::CacheHint{.type = "ephemeral", .ttl = std::string("1h")}),
                    systemPart("Project instructions")};
  request.tools = {toolDefinition("t1")};
  request.messages = {schema::user("hi")};
  request.cache = std::string("auto");
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(toolMarked(applied.tools));
  REQUIRE(systemMarked(applied.system) == 3);
  REQUIRE(messageMarked(applied.messages).empty());
  REQUIRE(sameRequest(cache_policy::applyCachePolicy(applied), applied));
}

TEST_CASE("marks the final leaf inside a tool namespace", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.messages = {schema::user("Hello")};
  auto space = std::make_shared<schema::ToolNamespace>();
  space->type = "namespace";
  space->name = "crm";
  space->tools = {toolDefinition("lookup"), toolDefinition("orders")};
  request.tools = {space};
  request.cache = objectPolicy(Json(), true);
  const auto applied = cache_policy::applyCachePolicy(request);
  const auto &namespaceEntry = std::get<std::shared_ptr<schema::ToolNamespace>>(applied.tools[0]);
  REQUIRE(!std::get<schema::ToolDefinition>(namespaceEntry->tools[0]).cache);
  REQUIRE(std::get<schema::ToolDefinition>(namespaceEntry->tools[1]).cache ==
          std::optional<schema::CacheHint>(schema::CacheHint{.type = "ephemeral"}));
}

TEST_CASE("a ttl-only policy keeps automatic placement", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Sys")};
  request.messages = {schema::user("hi")};
  request.cache = objectPolicy(Json(), std::nullopt, std::nullopt, std::string("1h"));
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(applied.system[0].cache == std::optional<schema::CacheHint>(
                                       schema::CacheHint{.type = "ephemeral", .ttl = std::string("1h")}));
  REQUIRE(applied.messages[0].index() == 1);
  const auto &user = std::get<schema::UserMessage>(applied.messages[0]);
  REQUIRE(std::get<schema::TextPart>(user.content[0]).cache ==
          std::optional<schema::CacheHint>(schema::CacheHint{.type = "ephemeral", .ttl = std::string("1h")}));
}

TEST_CASE("ttl in the policy flows through to wire markers", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.system = {systemPart("Sys")};
  request.messages = {schema::user("hi")};
  request.cache = objectPolicy(Json(), std::nullopt, true, std::string("1h"));
  const auto applied = cache_policy::applyCachePolicy(request);
  REQUIRE(applied.system[0].cache == std::optional<schema::CacheHint>(
                                       schema::CacheHint{.type = "ephemeral", .ttl = std::string("1h")}));
}

TEST_CASE("messages: { tail: 2 } marks the last 2 message boundaries", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.messages = {schema::user("u1"), schema::assistant("a1"), schema::user("u2"), schema::assistant("a2")};
  request.cache = objectPolicy(Json{{"tail", 2}});
  REQUIRE(messageMarked(cache_policy::applyCachePolicy(request).messages) == std::vector<size_t>({2, 3}));
}

TEST_CASE("'latest-assistant' marks the last assistant message", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.messages = {schema::user("u1"), schema::assistant("a1"), schema::user("u2")};
  request.cache = objectPolicy(Json("latest-assistant"));
  REQUIRE(messageMarked(cache_policy::applyCachePolicy(request).messages) == std::vector<size_t>({1}));
}

TEST_CASE("skips non-cacheable parts when placing message breakpoints", "[cache-policy]") {
  schema::ToolCallPart call{.id = "tc_1", .name = "lookup", .input = Json::object()};
  schema::SummaryCompactionPart summary{.provider = "anthropic", .text = std::string("summary")};
  schema::AssistantMessage assistant;
  assistant.content = {call, schema::CompactionPart(summary)};

  auto mixed = makeRequest(explicitModel());
  mixed.messages = {assistant};
  mixed.cache = objectPolicy(Json("latest-assistant"));
  const auto applied = cache_policy::applyCachePolicy(mixed);
  const auto &message = std::get<schema::AssistantMessage>(applied.messages[0]);
  REQUIRE(std::get<schema::ToolCallPart>(message.content[0]).cache ==
          std::optional<schema::CacheHint>(schema::CacheHint{.type = "ephemeral"}));
  REQUIRE(std::get<schema::CompactionPart>(message.content[1]) == schema::CompactionPart(summary));

  auto compactionOnly = makeRequest(explicitModel());
  schema::AssistantMessage only;
  only.content = {schema::CompactionPart(summary)};
  compactionOnly.messages = {only};
  compactionOnly.cache = objectPolicy(Json("latest-assistant"));
  REQUIRE(cache_policy::applyCachePolicy(compactionOnly) == compactionOnly);
}

TEST_CASE("returns the same request reference when policy is a no-op (pure function)", "[cache-policy]") {
  auto request = makeRequest(explicitModel());
  request.messages = {schema::user("hi")};
  request.cache = std::string("none");
  REQUIRE(sameRequest(cache_policy::applyCachePolicy(request), request));
}

TEST_CASE("deduplicates tools before counting cache hints", "[cache-policy]") {
  namespace anthropic = lazycode::ai::protocols::anthropic_messages;
  auto value = explicitModel();
  value.language->api = anthropic::api();
  value.language->api.host.baseURL = api::BaseURL(std::string("https://api.anthropic.test/v1/"));
  auto request = makeRequest(value);
  request.messages = {schema::user("Hello")};
  request.cache = schema::CachePolicyObject{.tools = true};
  const schema::CacheHint manual{"ephemeral"};
  const auto duplicate = [&](const std::string &description) {
    schema::ToolDefinition out = std::get<schema::ToolDefinition>(toolDefinition("lookup", manual));
    out.description = description;
    return schema::ToolEntry(out);
  };
  schema::ToolDefinition final;
  final.name = "lookup";
  final.description = "final";
  final.inputSchema = Json::parse(R"({"type": "object", "properties": {}})");
  request.tools = {duplicate("first"), duplicate("second"), duplicate("third"), duplicate("fourth"), schema::ToolEntry(final)};
  const auto prepared = route::client::prepareRequest(request);
  REQUIRE(prepared.tools.size() == 1);
  const auto &tool = std::get<schema::ToolDefinition>(prepared.tools[0]);
  REQUIRE(tool.name == "lookup");
  REQUIRE(tool.description == "final");
  REQUIRE(tool.cache.has_value());
}
