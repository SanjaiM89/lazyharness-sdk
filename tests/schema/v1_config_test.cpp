#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/config/agent.hpp"
#include "schema/config/command.hpp"
#include "schema/config/mcp.hpp"
#include "schema/config/provider.hpp"
#include "schema/mcp.hpp"
#include "schema/permission.hpp"
#include "schema/v1/config_agent.hpp"
#include "schema/v1/config_command.hpp"
#include "schema/v1/config_mcp.hpp"
#include "schema/v1/config_migrate.hpp"
#include "schema/v1/config_permission.hpp"
#include "schema/v1/config_plugin.hpp"
#include "schema/v1/config_provider.hpp"

using namespace lazycode::schema;
namespace cpv1 = config_permission_v1;
namespace ccv1 = config_command_v1;
namespace cplv1 = config_plugin_v1;
namespace cmv1 = config_mcp_v1;
namespace cprv1 = config_provider_v1;
namespace cav1 = config_agent_v1;
namespace cmg = config_migrate_v1;

TEST_CASE("v1 permission entries preserve source order at every level", "[v1-config]") {
  using OrderedJson = cpv1::OrderedJson;
  const auto input = OrderedJson::parse(R"({"*":"allow","custom":"deny","bash":{"git *":"ask","*":"deny"},"edit":"deny"})");
  const cpv1::Info decoded = cpv1::decode(input);
  const cpv1::Info expected = {
      {"*", cpv1::Rule(permission::Effect::allow)},
      {"custom", cpv1::Rule(permission::Effect::deny)},
      {"bash", cpv1::Rule(cpv1::Entries{{"git *", permission::Effect::ask}, {"*", permission::Effect::deny}})},
      {"edit", cpv1::Rule(permission::Effect::deny)},
  };
  REQUIRE(decoded == expected);
  REQUIRE(cpv1::encodeOrdered(decoded).dump() == input.dump());
  REQUIRE(cpv1::decode(OrderedJson::parse(R"("ask")")) ==
          cpv1::Info{{"*", cpv1::Rule(permission::Effect::ask)}});
}

TEST_CASE("v1 permission rejects arrays, action-only objects and non-action rules", "[v1-config]") {
  const auto invalid = [](const std::string &json) {
    REQUIRE_FALSE(lazycode::schema::decode<cpv1::Info>(Json::parse(json)).hasValue());
  };
  invalid(R"(["allow"])");
  invalid(R"({"bash":["allow"]})");
  invalid(R"({"question":{"*":"allow"}})");
  invalid(R"({"read":null})");
  invalid(R"({"read":"maybe"})");
  invalid(R"({"read":true})");
  invalid(R"(42)");
  invalid(R"({"websearch":["allow"]})");
  invalid(R"({"doom_loop":{"*":"ask"}})");
  const auto valid = lazycode::schema::decode<cpv1::Info>(Json{{"question", "deny"}, {"websearch", "ask"}, {"doom_loop", "allow"}});
  REQUIRE(valid.hasValue());
  REQUIRE(valid.value().size() == 3);
}

TEST_CASE("v1 agent normalization folds unknown keys into options and keeps name out", "[v1-config]") {
  using OrderedJson = cav1::OrderedJson;
  const auto input = OrderedJson::parse(R"({
    "name": "reviewer",
    "model": "test/model",
    "variant": "high",
    "temperature": 0.5,
    "top_p": 0.9,
    "prompt": "Review carefully.",
    "tools": {"edit": false, "write": false},
    "disable": false,
    "description": "Reviews changes",
    "mode": "subagent",
    "hidden": true,
    "options": {"existing": true},
    "color": "#112233",
    "steps": 10,
    "maxSteps": 20,
    "permission": {"read": "allow"},
    "custom": "preserved"
  })");
  const cav1::Info agent = cav1::decode(input);
  REQUIRE(agent.options.has_value());
  REQUIRE(agent.options->size() == 2);
  REQUIRE(agent.options->at("existing") == Json(true));
  REQUIRE(agent.options->at("custom") == Json("preserved"));
  REQUIRE_FALSE(agent.options->contains("name"));
  REQUIRE_FALSE(agent.options->contains("prompt"));
  REQUIRE(agent.rest.contains("name"));
  REQUIRE(agent.rest.at("name") == Json("reviewer"));
  REQUIRE(agent.steps == std::optional<int64_t>(10));
  REQUIRE(agent.maxSteps == std::optional<int64_t>(20));
  REQUIRE(agent.color == std::optional<std::string>("#112233"));
  REQUIRE(agent.mode == std::optional<agent::Mode>(agent::Mode::subagent));
  REQUIRE(agent.permission.has_value());
  const cpv1::Info expectedPermission = {
      {"edit", cpv1::Rule(permission::Effect::deny)},
      {"read", cpv1::Rule(permission::Effect::allow)},
  };
  REQUIRE(*agent.permission == expectedPermission);
}

TEST_CASE("v1 agent tools become ordered permissions and maxSteps falls back to steps", "[v1-config]") {
  using OrderedJson = cav1::OrderedJson;
  const auto agent = cav1::decode(OrderedJson::parse(R"({
    "tools": {"write": true, "patch": false, "bash": true},
    "permission": {"write": "ask", "task": "deny"},
    "maxSteps": 7,
    "color": "warning"
  })"));
  REQUIRE(agent.steps == std::optional<int64_t>(7));
  REQUIRE(agent.color == std::optional<std::string>("warning"));
  const cpv1::Info expected = {
      {"edit", cpv1::Rule(permission::Effect::deny)},
      {"bash", cpv1::Rule(permission::Effect::allow)},
      {"write", cpv1::Rule(permission::Effect::ask)},
      {"task", cpv1::Rule(permission::Effect::deny)},
  };
  REQUIRE(agent.permission.has_value());
  REQUIRE(*agent.permission == expected);
  REQUIRE_FALSE(decode<cav1::Info>(Json{{"color", "bogus"}}).hasValue());
  REQUIRE_FALSE(decode<cav1::Info>(Json{{"steps", 0}}).hasValue());
  REQUIRE_FALSE(decode<cav1::Info>(Json{{"temperature", "hot"}}).hasValue());
  REQUIRE_FALSE(decode<cav1::Info>(Json{{"mode", "hidden"}}).hasValue());
}

TEST_CASE("v1 command plugin and mcp schemas validate their fields", "[v1-config]") {
  const auto command = decode<ccv1::Info>(
      Json{{"template", "Review"}, {"description", "Review code"}, {"model", "anthropic/claude"}, {"variant", "high"}});
  REQUIRE(command.hasValue());
  REQUIRE(command.value().template_ == "Review");
  REQUIRE(command.value().subtask == std::nullopt);
  REQUIRE_FALSE(decode<ccv1::Info>(Json{{"description", "missing template"}}).hasValue());
  REQUIRE_FALSE(decode<ccv1::Info>(Json{{"template", "x"}, {"subtask", "yes"}}).hasValue());

  const auto simple = decode<cplv1::Spec>(Json("pkg"));
  REQUIRE(simple.hasValue());
  REQUIRE(std::get<std::string>(simple.value()) == "pkg");
  const auto tuple = decode<cplv1::Spec>(Json::parse(R"(["pkg",{"a":1}])"));
  REQUIRE(tuple.hasValue());
  REQUIRE(std::get<cplv1::Entry>(tuple.value()).first == "pkg");
  REQUIRE(std::get<cplv1::Entry>(tuple.value()).second.at("a") == Json(1));
  REQUIRE_FALSE(decode<cplv1::Spec>(Json::parse(R"(["pkg"])")).hasValue());
  REQUIRE_FALSE(decode<cplv1::Spec>(Json::parse(R"(["pkg",[]])")).hasValue());
  REQUIRE_FALSE(decode<cplv1::Spec>(Json(1)).hasValue());

  const auto local = decode<cmv1::Info>(Json::parse(
      R"({"type":"local","command":["node","server.js"],"cwd":"sub","environment":{"A":"1"},"enabled":false,"codemode":true,"timeout":10000,"protocol":"auto"})"));
  REQUIRE(local.hasValue());
  REQUIRE(std::holds_alternative<cmv1::Local>(local.value()));
  const cmv1::Local &parsedLocal = std::get<cmv1::Local>(local.value());
  REQUIRE(parsedLocal.timeout == std::optional<int64_t>(10000));
  REQUIRE(parsedLocal.protocol == std::optional<mcp::Protocol>(mcp::Protocol::auto_));
  REQUIRE(parsedLocal.enabled == std::optional<bool>(false));

  const auto remote = decode<cmv1::Info>(Json::parse(
      R"({"type":"remote","url":"https://example.com","headers":{"X":"1"},"oauth":{"clientId":"c","callbackPort":19876},"timeout":20000})"));
  REQUIRE(remote.hasValue());
  REQUIRE(std::holds_alternative<cmv1::Remote>(remote.value()));
  const cmv1::Remote &parsedRemote = std::get<cmv1::Remote>(remote.value());
  REQUIRE(parsedRemote.oauth.has_value());
  REQUIRE(std::holds_alternative<cmv1::OAuth>(*parsedRemote.oauth));
  REQUIRE(std::get<cmv1::OAuth>(*parsedRemote.oauth).callbackPort == std::optional<int64_t>(19876));

  const auto noOauth = decode<cmv1::Info>(Json{{"type", "remote"}, {"url", "https://example.com"}, {"oauth", false}});
  REQUIRE(noOauth.hasValue());
  REQUIRE(std::holds_alternative<bool>(*std::get<cmv1::Remote>(noOauth.value()).oauth));

  REQUIRE_FALSE(decode<cmv1::Info>(Json::parse(R"({"type":"local","command":["x"],"timeout":0})")).hasValue());
  REQUIRE_FALSE(decode<cmv1::Info>(Json::parse(R"({"type":"local","command":["x"],"timeout":-5})")).hasValue());
  REQUIRE_FALSE(decode<cmv1::Info>(Json::parse(R"({"type":"local","command":["x"],"timeout":1.5})")).hasValue());
  REQUIRE_FALSE(decode<cmv1::Info>(Json::parse(R"({"type":"remote","url":"u","oauth":true})")).hasValue());
  REQUIRE_FALSE(
      decode<cmv1::Info>(Json::parse(R"({"type":"remote","url":"u","oauth":{"callbackPort":0}})")).hasValue());
  REQUIRE_FALSE(
      decode<cmv1::Info>(Json::parse(R"({"type":"remote","url":"u","oauth":{"callbackPort":65536}})")).hasValue());
  REQUIRE_FALSE(decode<cmv1::Info>(Json::parse(R"({"type":"socket"})")).hasValue());
}

TEST_CASE("v1 provider schemas decode models, options and variants", "[v1-config]") {
  const auto info = decode<cprv1::Info>(Json::parse(R"({
    "api": "https://api.example",
    "name": "Example",
    "env": ["EXAMPLE_KEY"],
    "npm": "@ai-sdk/openai",
    "options": {"apiKey": "secret", "timeout": false, "headerTimeout": 5000, "chunkTimeout": 100, "organization": "org"},
    "models": {
      "chat": {
        "id": "chat-1",
        "interleaved": {"field": "reasoning"},
        "cost": {"input": 3, "output": 15, "cache_read": 0.3, "context_over_200k": {"input": 6, "output": 22.5}},
        "limit": {"context": 200000, "output": 8192},
        "modalities": {"input": ["text", "image"], "output": ["text"]},
        "status": "deprecated",
        "provider": {"npm": "@ai-sdk/openai-compatible", "api": "https://model.example"},
        "options": {"reasoningEffort": "high"},
        "headers": {"x-model": "1"},
        "variants": {"fast": {"disabled": true, "temperature": 0.2}}
      }
    }
  })"));
  REQUIRE(info.hasValue());
  const cprv1::Info &parsed = info.value();
  REQUIRE(parsed.npm == std::optional<std::string>("@ai-sdk/openai"));
  REQUIRE(parsed.options.has_value());
  REQUIRE(parsed.options->apiKey == std::optional<std::string>("secret"));
  REQUIRE(parsed.options->setCacheKey == std::nullopt);
  REQUIRE(parsed.options->timeout.has_value());
  REQUIRE(std::holds_alternative<bool>(*parsed.options->timeout));
  REQUIRE(parsed.options->headerTimeout.has_value());
  REQUIRE(std::get<int64_t>(*parsed.options->headerTimeout) == 5000);
  REQUIRE(parsed.options->chunkTimeout == std::optional<int64_t>(100));
  REQUIRE(parsed.options->rest.at("organization") == Json("org"));
  REQUIRE(parsed.models.has_value());
  const cprv1::Model &model = parsed.models->at("chat");
  REQUIRE(model.id == std::optional<std::string>("chat-1"));
  REQUIRE(std::holds_alternative<cprv1::InterleavedField>(*model.interleaved));
  REQUIRE(std::get<cprv1::InterleavedField>(*model.interleaved).field == "reasoning");
  REQUIRE(model.cost->input == 3);
  REQUIRE(model.cost->context_over_200k.has_value());
  REQUIRE(model.cost->context_over_200k->output == 22.5);
  REQUIRE(model.limit->context == std::optional<double>(200000));
  REQUIRE(model.modalities->input->size() == 2);
  REQUIRE(model.status == std::optional<cprv1::ModelStatus>(cprv1::ModelStatus::deprecated));
  REQUIRE(model.provider->api == std::optional<std::string>("https://model.example"));
  REQUIRE(model.variants->at("fast").disabled == std::optional<bool>(true));
  REQUIRE(model.variants->at("fast").rest.at("temperature") == Json(0.2));

  REQUIRE_FALSE(decode<cprv1::Info>(Json::parse(R"({"options":{"timeout":0}})")).hasValue());
  REQUIRE_FALSE(decode<cprv1::Info>(Json::parse(R"({"options":{"timeout":true}})")).hasValue());
  REQUIRE_FALSE(decode<cprv1::Info>(Json::parse(R"({"options":{"chunkTimeout":0}})")).hasValue());
  REQUIRE_FALSE(decode<cprv1::Info>(Json::parse(R"({"models":{"m":{"modalities":{"input":["bogus"]}}}})")).hasValue());
  REQUIRE_FALSE(decode<cprv1::Info>(Json::parse(R"({"models":{"m":{"status":"retired"}}})")).hasValue());
  REQUIRE_FALSE(decode<cprv1::Info>(Json::parse(R"({"models":{"m":{"cost":{"input":1}}}})")).hasValue());
  REQUIRE_FALSE(decode<cprv1::Info>(Json::parse(R"({"models":{"m":{"interleaved":{"other":true}}}})")).hasValue());
}

TEST_CASE("v1 permission migration renames actions and flattens resources", "[v1-config]") {
  using OrderedJson = cpv1::OrderedJson;
  const cpv1::Info info = cpv1::decode(OrderedJson::parse(R"({
    "task": "ask",
    "bash": {"git status": "allow", "*": "deny"},
    "write": "deny",
    "apply_patch": "deny",
    "read": "allow"
  })"));
  const auto migrated = cmg::permissions(info);
  REQUIRE(migrated.has_value());
  const std::vector<permission::Rule> expected = {
      {"subagent", "*", permission::Effect::ask},
      {"shell", "git status", permission::Effect::allow},
      {"shell", "*", permission::Effect::deny},
      {"edit", "*", permission::Effect::deny},
      {"edit", "*", permission::Effect::deny},
      {"read", "*", permission::Effect::allow},
  };
  REQUIRE(*migrated == expected);
  REQUIRE_FALSE(cmg::permissions(std::nullopt).has_value());
  REQUIRE_FALSE(cmg::permissions(cpv1::Info{}).has_value());
  REQUIRE(cmg::normalizeAction("patch") == "edit");
  REQUIRE(cmg::normalizeAction("task") == "subagent");
  REQUIRE(cmg::normalizeAction("bash") == "shell");
  REQUIRE(cmg::normalizeAction("experimental_image_generate") == "generate_image");
  REQUIRE(cmg::normalizeAction("experimental_video_generate") == "generate_video");
  REQUIRE(cmg::renamedTool("read") == "read");
}

TEST_CASE("v1 agent and command migration map models, request bodies and permissions", "[v1-config]") {
  using OrderedJson = cav1::OrderedJson;
  const cav1::Info agent = cav1::decode(OrderedJson::parse(R"({
    "model": "google-vertex-anthropic/claude#embedded",
    "variant": "ignored",
    "temperature": 0.2,
    "top_p": 0.9,
    "prompt": "Review.",
    "disable": true,
    "description": "Reviews",
    "mode": "primary",
    "hidden": true,
    "color": "warning",
    "steps": 4,
    "tools": {"bash": false},
    "permission": {"read": "allow"}
  })"));
  const config::agent::Info migrated = cmg::migrateAgent(agent);
  REQUIRE(migrated.model ==
          std::optional<config::model::Selection>(config::model::Selection{"google-vertex", "claude", "embedded"}));
  REQUIRE(migrated.request.has_value());
  REQUIRE(migrated.request->headers == std::nullopt);
  REQUIRE(migrated.request->body.has_value());
  REQUIRE(migrated.request->body->at("temperature") == Json(0.2));
  REQUIRE(migrated.request->body->at("top_p") == Json(0.9));
  REQUIRE(migrated.system == std::optional<std::string>("Review."));
  REQUIRE(migrated.description == std::optional<std::string>("Reviews"));
  REQUIRE(migrated.mode == std::optional<agent::Mode>(agent::Mode::primary));
  REQUIRE(migrated.hidden == std::optional<bool>(true));
  REQUIRE(migrated.color == std::optional<std::string>("#aaaaaa"));
  REQUIRE(migrated.steps == std::optional<int64_t>(4));
  REQUIRE(migrated.disabled == std::optional<bool>(true));
  const std::vector<permission::Rule> expectedPermissions = {
      {"shell", "*", permission::Effect::deny},
      {"read", "*", permission::Effect::allow},
  };
  REQUIRE(migrated.permissions == std::optional<std::vector<permission::Rule>>(expectedPermissions));

  const auto hexAgent = cmg::migrateAgent(cav1::decode(OrderedJson::parse(R"({"color":"#aabbcc"})")));
  REQUIRE(hexAgent.color == std::optional<std::string>("#aabbcc"));

  const auto noVariant = cmg::modelSelection(std::optional<std::string>("provider/model"),
                                             std::optional<std::string>("#bad"));
  REQUIRE(noVariant.has_value());
  REQUIRE(noVariant->variant == std::nullopt);
  const auto emptyVariant =
      cmg::modelSelection(std::optional<std::string>("provider/model"), std::optional<std::string>(""));
  REQUIRE(emptyVariant.has_value());
  REQUIRE(emptyVariant->variant == std::nullopt);
  const auto outerVariant = cmg::modelSelection(std::optional<std::string>("azure-cognitive-services/deploy"),
                                                std::optional<std::string>("high"));
  REQUIRE(outerVariant ==
          std::optional<config::model::Selection>(config::model::Selection{"azure", "deploy", "high"}));
  REQUIRE_FALSE(cmg::modelSelection(std::optional<std::string>("not a reference")).has_value());
  REQUIRE_FALSE(cmg::modelSelection(std::nullopt).has_value());

  const ccv1::Info command =
      decode<ccv1::Info>(Json{{"template", "Review changes"},
                              {"description", "Review code"},
                              {"agent", "reviewer"},
                              {"model", "anthropic/claude"},
                              {"variant", "high"},
                              {"subtask", false}})
          .value();
  const config::command::Info migratedCommand = cmg::migrateCommand(command);
  REQUIRE(migratedCommand.template_ == "Review changes");
  REQUIRE(migratedCommand.description == std::optional<std::string>("Review code"));
  REQUIRE(migratedCommand.agent == std::optional<std::string>("reviewer"));
  REQUIRE(migratedCommand.model ==
          std::optional<config::model::Selection>(config::model::Selection{"anthropic", "claude", "high"}));
  REQUIRE(migratedCommand.subagent == std::optional<bool>(false));
}

TEST_CASE("v1 MCP migration maps enabled, single timeouts and snake_case oauth", "[v1-config]") {
  const auto local = decode<cmv1::Info>(Json::parse(
                          R"({"type":"local","command":["node","server.js"],"enabled":false,"codemode":true,"timeout":10000})"))
                          .value();
  const mcp::ServerConfig migratedLocal = cmg::migrateMcp(local);
  REQUIRE(std::holds_alternative<mcp::LocalConfig>(migratedLocal));
  const mcp::LocalConfig &parsedLocal = std::get<mcp::LocalConfig>(migratedLocal);
  REQUIRE(parsedLocal.command == std::vector<std::string>{"node", "server.js"});
  REQUIRE(parsedLocal.disabled == std::optional<bool>(true));
  REQUIRE(parsedLocal.codemode == std::optional<bool>(true));
  REQUIRE(parsedLocal.timeout ==
          std::optional<mcp::TimeoutConfig>(mcp::TimeoutConfig{10000, 10000, 10000}));

  const auto remote = decode<cmv1::Info>(Json::parse(
                          R"({"type":"remote","url":"https://mcp.example.com","headers":{"X":"1"},"oauth":{"clientId":"client","clientSecret":"secret","scope":"read","callbackPort":19876,"redirectUri":"http://127.0.0.1/cb"},"timeout":20000})"))
                          .value();
  const mcp::ServerConfig migratedRemote = cmg::migrateMcp(remote);
  REQUIRE(std::holds_alternative<mcp::RemoteConfig>(migratedRemote));
  const mcp::RemoteConfig &parsedRemote = std::get<mcp::RemoteConfig>(migratedRemote);
  REQUIRE(parsedRemote.url == "https://mcp.example.com");
  REQUIRE(parsedRemote.headers->at("X") == "1");
  REQUIRE(parsedRemote.oauth.has_value());
  REQUIRE(std::holds_alternative<mcp::OAuthConfig>(*parsedRemote.oauth));
  const mcp::OAuthConfig &oauth = std::get<mcp::OAuthConfig>(*parsedRemote.oauth);
  REQUIRE(oauth.client_id == std::optional<std::string>("client"));
  REQUIRE(oauth.client_secret == std::optional<std::string>("secret"));
  REQUIRE(oauth.scope == std::optional<std::string>("read"));
  REQUIRE(oauth.callback_port == std::optional<int64_t>(19876));
  REQUIRE(oauth.redirect_uri == std::optional<std::string>("http://127.0.0.1/cb"));
  REQUIRE(parsedRemote.timeout ==
          std::optional<mcp::TimeoutConfig>(mcp::TimeoutConfig{20000, 20000, 20000}));
  REQUIRE(parsedRemote.disabled == std::nullopt);

  const auto disabledOauth = decode<cmv1::Info>(Json{{"type", "remote"}, {"url", "u"}, {"oauth", false}}).value();
  const mcp::ServerConfig migratedDisabledOauth = cmg::migrateMcp(disabledOauth);
  const mcp::RemoteConfig &parsedDisabledOauth = std::get<mcp::RemoteConfig>(migratedDisabledOauth);
  REQUIRE(parsedDisabledOauth.oauth.has_value());
  REQUIRE(std::holds_alternative<bool>(*parsedDisabledOauth.oauth));
  REQUIRE(std::get<bool>(*parsedDisabledOauth.oauth) == false);
  REQUIRE(cmg::migrateMcpTimeout(50) == mcp::TimeoutConfig{50, 50, 50});
}

TEST_CASE("v1 provider migration folds options, packages, models and variants", "[v1-config]") {
  REQUIRE(cmg::packageSpecifier("@opencode-ai/ai/providers/openai") == "@opencode/ai/providers/openai");
  REQUIRE(cmg::packageSpecifier("aisdk:@ai-sdk/openai") == "aisdk:@ai-sdk/openai");
  REQUIRE(cmg::packageSpecifier("@ai-sdk/openai") == "aisdk:@ai-sdk/openai");
  REQUIRE(cmg::packageSpecifier("@opencode/ai/providers/openai") == "@opencode/ai/providers/openai");
  REQUIRE(cmg::providerID("azure-cognitive-services") == "azure");
  REQUIRE(cmg::providerID("google-vertex-anthropic") == "google-vertex");
  REQUIRE(cmg::providerID("anthropic") == "anthropic");

  const auto bedrock = decode<cprv1::Info>(Json::parse(R"({
    "npm": "@ai-sdk/amazon-bedrock",
    "models": {"claude": {"provider": {"npm": "@ai-sdk/anthropic"}}},
    "options": {"headers": {"x-test": "1"}, "body": {"trace": true}, "region": "us-east-1", "profile": "dev"}
  })")).value();
  const config::provider::Info migratedBedrock = cmg::migrateProvider("bedrock", bedrock);
  REQUIRE(migratedBedrock.package == std::optional<std::string>("aisdk:@ai-sdk/amazon-bedrock"));
  REQUIRE(migratedBedrock.models.has_value());
  REQUIRE(migratedBedrock.models->at("claude").package == std::optional<std::string>("aisdk:@ai-sdk/anthropic"));
  REQUIRE(migratedBedrock.settings.has_value());
  REQUIRE(migratedBedrock.settings->rest.at("region") == Json("us-east-1"));
  REQUIRE(migratedBedrock.settings->rest.at("profile") == Json("dev"));
  REQUIRE(migratedBedrock.headers ==
          std::optional<std::map<std::string, std::string>>(std::map<std::string, std::string>{{"x-test", "1"}}));
  REQUIRE(migratedBedrock.body.has_value());
  REQUIRE(migratedBedrock.body->at("trace") == Json(true));
}

TEST_CASE("v1 provider migration special-cases Azure and Vertex Anthropic packages", "[v1-config]") {
  const auto azure = decode<cprv1::Info>(Json::parse(R"({
    "npm": "@ai-sdk/azure",
    "env": ["AZURE_COGNITIVE_SERVICES_RESOURCE_NAME", "AZURE_COGNITIVE_SERVICES_API_KEY"],
    "models": {"deployment": {}}
  })")).value();
  const config::provider::Info migratedAzure = cmg::migrateProvider("azure-cognitive-services", azure);
  REQUIRE(migratedAzure.env == std::optional<std::vector<std::string>>({"AZURE_COGNITIVE_SERVICES_API_KEY"}));
  REQUIRE(migratedAzure.package == std::optional<std::string>("aisdk:@ai-sdk/azure"));
  REQUIRE(migratedAzure.models.has_value());
  REQUIRE(migratedAzure.models->contains("deployment"));

  const auto compatible = decode<cprv1::Info>(Json::parse(R"({
    "npm": "@ai-sdk/openai-compatible",
    "env": ["AZURE_COGNITIVE_SERVICES_RESOURCE_NAME", "AZURE_COGNITIVE_SERVICES_API_KEY"]
  })")).value();
  const config::provider::Info migratedCompatible = cmg::migrateProvider("azure-cognitive-services", compatible);
  REQUIRE(migratedCompatible.env == std::optional<std::vector<std::string>>({"AZURE_COGNITIVE_SERVICES_API_KEY"}));
  REQUIRE(migratedCompatible.package == std::optional<std::string>("aisdk:@ai-sdk/openai-compatible"));
  REQUIRE(migratedCompatible.settings.has_value());
  REQUIRE(migratedCompatible.settings->rest.at("baseURL") ==
          Json("https://${AZURE_COGNITIVE_SERVICES_RESOURCE_NAME}.cognitiveservices.azure.com/openai"));

  const auto vertex = decode<cprv1::Info>(Json::parse(R"({
    "npm": "@ai-sdk/google-vertex/anthropic",
    "options": {"project": "test-project", "location": "us-central1"},
    "models": {"claude-sonnet": {}}
  })")).value();
  const config::provider::Info migratedVertex = cmg::migrateProvider("google-vertex-anthropic", vertex);
  REQUIRE(migratedVertex.package == std::nullopt);
  REQUIRE(migratedVertex.settings.has_value());
  REQUIRE(migratedVertex.settings->rest.at("project") == Json("test-project"));
  REQUIRE(migratedVertex.settings->rest.at("location") == Json("us-central1"));
  REQUIRE(migratedVertex.models.has_value());
  REQUIRE(migratedVertex.models->at("claude-sonnet").package ==
          std::optional<std::string>("aisdk:@ai-sdk/google-vertex/anthropic"));

  const auto vertexNoNpm = decode<cprv1::Info>(Json::parse(R"({"models":{"claude":{}}})")).value();
  const config::provider::Info migratedVertexNoNpm = cmg::migrateProvider("google-vertex-anthropic", vertexNoNpm);
  REQUIRE(migratedVertexNoNpm.package == std::nullopt);
  REQUIRE(migratedVertexNoNpm.models->at("claude").package ==
          std::optional<std::string>("aisdk:@ai-sdk/google-vertex/anthropic"));
}

TEST_CASE("v1 model migration handles interleaved, compatibility and option splitting", "[v1-config]") {
  const auto providerInfo = decode<cprv1::Info>(Json::parse(R"({
    "npm": "@ai-sdk/openai-compatible",
    "options": {"baseURL": "https://litellm.example/v1"},
    "models": {
      "glm": {
        "options": {"reasoningEffort": "high", "allowed_openai_params": ["reasoning_effort"]},
        "variants": {"thinking": {"chat_template_kwargs": {"enable_thinking": true}}}
      }
    }
  })")).value();
  const config::provider::Info migrated = cmg::migrateProvider("litellm", providerInfo);
  REQUIRE(migrated.package == std::optional<std::string>("aisdk:@ai-sdk/openai-compatible"));
  const config::provider::ModelConfig &glm = migrated.models->at("glm");
  REQUIRE(glm.settings.has_value());
  REQUIRE(glm.settings->rest.at("reasoningEffort") == Json("high"));
  REQUIRE(glm.body.has_value());
  REQUIRE(glm.body->at("allowed_openai_params") == Json::array({"reasoning_effort"}));
  REQUIRE(glm.variants.has_value());
  REQUIRE(glm.variants->size() == 1);
  REQUIRE(glm.variants->at(0).id == "thinking");
  REQUIRE(glm.variants->at(0).settings.has_value());
  REQUIRE(glm.variants->at(0).settings->rest.empty());
  REQUIRE(glm.variants->at(0).body.has_value());
  REQUIRE(glm.variants->at(0).body->at("chat_template_kwargs") ==
          Json{{"enable_thinking", true}});

  const auto nonCompatible = decode<cprv1::Info>(Json::parse(R"({
    "npm": "@ai-sdk/anthropic",
    "models": {"model": {"options": {"effort": "high", "taskBudget": 4096, "metadata": {"userId": "user-1"}}}}
  })")).value();
  const config::provider::Info migratedAnthropic = cmg::migrateProvider("anthropic", nonCompatible);
  const config::provider::ModelConfig &model = migratedAnthropic.models->at("model");
  REQUIRE(model.settings.has_value());
  REQUIRE(model.settings->rest.at("effort") == Json("high"));
  REQUIRE(model.settings->rest.at("taskBudget") == Json(4096));
  REQUIRE(model.settings->rest.at("metadata") == Json{{"userId", "user-1"}});
  REQUIRE(model.body == std::nullopt);

  const auto interleaved = decode<cprv1::Info>(Json::parse(R"({
    "models": {
      "object": {"interleaved": {"field": "vendor_reasoning"}},
      "string": {"interleaved": "reasoning_text"},
      "boolean": {"interleaved": true}
    }
  })")).value();
  const config::provider::Info migratedInterleaved = cmg::migrateProvider("custom", interleaved);
  REQUIRE(migratedInterleaved.models->at("object").compatibility.has_value());
  REQUIRE(migratedInterleaved.models->at("object").compatibility->reasoningField ==
          std::optional<std::string>("vendor_reasoning"));
  REQUIRE(migratedInterleaved.models->at("string").compatibility->reasoningField ==
          std::optional<std::string>("reasoning_text"));
  REQUIRE(migratedInterleaved.models->at("boolean").compatibility == std::nullopt);
}

TEST_CASE("v1 model migration moves thinking block binding opt-out to compatibility", "[v1-config]") {
  const auto info = decode<cprv1::Info>(Json::parse(R"({
    "models": {
      "only": {"options": {"thinking": {"blockBinding": false}, "reasoningEffort": "high"}},
      "mixed": {"options": {"thinking": {"blockBinding": false, "budget": 100}, "reasoningConfig": {"blockBinding": false, "keep": true}, "other": 1}},
      "enabled": {"interleaved": "reasoning", "options": {"thinking": {"blockBinding": true, "keep": 2}}}
    }
  })")).value();
  const config::provider::Info migrated = cmg::migrateProvider("custom", info);
  const config::provider::ModelConfig &only = migrated.models->at("only");
  REQUIRE(only.settings.has_value());
  REQUIRE_FALSE(only.settings->rest.contains("thinking"));
  REQUIRE(only.settings->rest.at("reasoningEffort") == Json("high"));
  REQUIRE(only.compatibility.has_value());
  REQUIRE(only.compatibility->supportsThinkingBlockBinding == std::optional<bool>(false));

  const config::provider::ModelConfig &mixed = migrated.models->at("mixed");
  REQUIRE(mixed.settings->rest.at("thinking") == Json{{"budget", 100}});
  REQUIRE(mixed.settings->rest.at("reasoningConfig") == Json{{"keep", true}});
  REQUIRE(mixed.settings->rest.at("other") == Json(1));
  REQUIRE(mixed.compatibility->supportsThinkingBlockBinding == std::optional<bool>(false));

  const config::provider::ModelConfig &enabled = migrated.models->at("enabled");
  REQUIRE(enabled.settings->rest.at("thinking") == Json{{"blockBinding", true}, {"keep", 2}});
  REQUIRE(enabled.compatibility.has_value());
  REQUIRE(enabled.compatibility->reasoningField == std::optional<std::string>("reasoning"));
  REQUIRE(enabled.compatibility->supportsThinkingBlockBinding == std::nullopt);
}

TEST_CASE("v1 model migration maps costs, limits, capabilities, headers and variants", "[v1-config]") {
  const auto info = decode<cprv1::Info>(Json::parse(R"({
    "models": {
      "tiered": {
        "id": "m-1",
        "name": "Tiered",
        "family": "family",
        "tool_call": true,
        "modalities": {"input": ["text", "pdf"], "output": ["text"]},
        "cost": {"input": 3, "output": 15, "cache_read": 0.3, "cache_write": 3.75, "context_over_200k": {"input": 6, "output": 22.5, "cache_read": 0.6}},
        "limit": {"context": 200000.9, "input": 100, "output": 9007199254740993},
        "status": "deprecated",
        "headers": {"x-model": "1"},
        "provider": {"api": "https://model.example"},
        "options": {"reasoningEffort": "high"},
        "variants": {"fast": {"disabled": true, "temperature": 0.2}}
      }
    }
  })")).value();
  const config::provider::Info migrated = cmg::migrateProvider("custom", info);
  const config::provider::ModelConfig &model = migrated.models->at("tiered");
  REQUIRE(model.modelID == std::optional<std::string>("m-1"));
  REQUIRE(model.name == std::optional<std::string>("Tiered"));
  REQUIRE(model.family == std::optional<std::string>("family"));
  REQUIRE(model.capabilities.has_value());
  REQUIRE(model.capabilities->tools == std::optional<bool>(true));
  REQUIRE(model.capabilities->input == std::optional<std::vector<std::string>>({"text", "pdf"}));
  REQUIRE(model.capabilities->output == std::optional<std::vector<std::string>>({"text"}));
  REQUIRE(model.cost.has_value());
  const auto &costs = std::get<std::vector<config::provider::Cost>>(*model.cost);
  REQUIRE(costs.size() == 2);
  REQUIRE(costs[0].tier == std::nullopt);
  REQUIRE(costs[0].input == 3);
  REQUIRE(costs[0].output == 15);
  REQUIRE(costs[0].cache.has_value());
  REQUIRE(costs[0].cache->read == std::optional<double>(0.3));
  REQUIRE(costs[0].cache->write == std::optional<double>(3.75));
  REQUIRE(costs[1].tier == std::optional<config::provider::CostTier>(config::provider::CostTier{200000}));
  REQUIRE(costs[1].input == 6);
  REQUIRE(costs[1].output == 22.5);
  REQUIRE(costs[1].cache->read == std::optional<double>(0.6));
  REQUIRE(costs[1].cache->write == std::nullopt);
  REQUIRE(model.limit.has_value());
  REQUIRE(model.limit->context == std::optional<int64_t>(200000));
  REQUIRE(model.limit->input == std::optional<int64_t>(100));
  REQUIRE(model.limit->output == std::optional<int64_t>(9007199254740991));
  REQUIRE(model.disabled == std::optional<bool>(true));
  REQUIRE(model.headers ==
          std::optional<std::map<std::string, std::string>>(std::map<std::string, std::string>{{"x-model", "1"}}));
  REQUIRE(model.settings.has_value());
  REQUIRE(model.settings->rest.at("baseURL") == Json("https://model.example"));
  REQUIRE(model.settings->rest.at("reasoningEffort") == Json("high"));
  REQUIRE(model.variants.has_value());
  REQUIRE(model.variants->at(0).id == "fast");
  REQUIRE(model.variants->at(0).settings.has_value());
  REQUIRE(model.variants->at(0).settings->rest.at("temperature") == Json(0.2));

  const auto capabilitiesOnly = decode<cprv1::Info>(Json::parse(R"({"models":{"m":{"modalities":{"input":[]}}}})")).value();
  const config::provider::Info migratedCapabilities = cmg::migrateProvider("custom", capabilitiesOnly);
  const config::provider::ModelConfig &capModel = migratedCapabilities.models->at("m");
  REQUIRE(capModel.capabilities.has_value());
  REQUIRE(capModel.capabilities->tools == std::nullopt);
  REQUIRE(capModel.capabilities->input == std::optional<std::vector<std::string>>(std::vector<std::string>{}));
  REQUIRE(capModel.capabilities->output == std::nullopt);
}

TEST_CASE("v1 provider migration handles cache key compatibility, api override and enterprise url", "[v1-config]") {
  const auto info = decode<cprv1::Info>(Json::parse(R"({
    "npm": "@ai-sdk/openai",
    "api": "https://api.example",
    "options": {
      "apiKey": "secret",
      "baseURL": "",
      "enterpriseUrl": "https://ghe.example",
      "setCacheKey": true,
      "organization": "org",
      "headers": {"x-a": "1", "skip": 2}
    },
    "models": {"m": {"provider": {"api": "https://model.example"}}}
  })")).value();
  const config::provider::Info migrated = cmg::migrateProvider("openai", info);
  REQUIRE(migrated.compatibility.has_value());
  REQUIRE(migrated.compatibility->supportsPromptCacheKey == std::optional<bool>(true));
  REQUIRE(migrated.settings.has_value());
  REQUIRE(migrated.settings->rest.at("apiKey") == Json("secret"));
  REQUIRE(migrated.settings->rest.at("baseURL") == Json("https://api.example"));
  REQUIRE(migrated.settings->rest.at("organization") == Json("org"));
  REQUIRE_FALSE(migrated.settings->rest.contains("setCacheKey"));
  REQUIRE_FALSE(migrated.settings->rest.contains("enterpriseUrl"));
  REQUIRE(migrated.headers ==
          std::optional<std::map<std::string, std::string>>(std::map<std::string, std::string>{{"x-a", "1"}}));
  REQUIRE(migrated.body == std::nullopt);
  REQUIRE(migrated.models->at("m").settings.has_value());
  REQUIRE(migrated.models->at("m").settings->rest.at("baseURL") == Json("https://model.example"));

  const auto explicitBase = decode<cprv1::Info>(Json::parse(R"({
    "api": "https://api.example",
    "options": {"baseURL": "https://explicit.example"},
    "models": {},
    "headers": {"x-model": "1"}
  })")).value();
  const config::provider::Info migratedExplicit = cmg::migrateProvider("custom", explicitBase);
  REQUIRE(migratedExplicit.settings->rest.at("baseURL") == Json("https://explicit.example"));
  REQUIRE(migratedExplicit.headers == std::nullopt);
  REQUIRE(migratedExplicit.models.has_value());
  REQUIRE(migratedExplicit.models->empty());
}

TEST_CASE("v1 plugin and provider schemas round-trip stable values", "[v1-config]") {
  const ccv1::Info command{"run", "Run it", "agent", "provider/model", "high", true};
  REQUIRE(decode<ccv1::Info>(encode(command)).value() == command);
  const cplv1::Spec plugin = std::make_pair(std::string("pkg"), cplv1::Options{{"a", 1}});
  REQUIRE(decode<cplv1::Spec>(encode(plugin)).value() == plugin);
  const cprv1::Info provider = decode<cprv1::Info>(Json{{"name", "P"}, {"env", Json::array({"K"})}}).value();
  REQUIRE(decode<cprv1::Info>(encode(provider)).value() == provider);
}
