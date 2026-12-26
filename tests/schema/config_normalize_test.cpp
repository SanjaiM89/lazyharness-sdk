#include <catch2/catch_test_macros.hpp>

#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config.hpp"
#include "schema/config_normalize.hpp"
#include "schema/config/warming.hpp"
#include "schema/permission.hpp"

using namespace lazycode::schema;
namespace cn = lazycode::schema::config_normalize;

namespace {

using OrderedJson = cn::OrderedJson;

OrderedJson parseOrdered(std::string_view text) { return OrderedJson::parse(text); }

cn::Outcome normalizeText(std::string_view text) { return cn::normalize(parseOrdered(text)); }

Json plain(const cn::Outcome &outcome) { return Json(outcome.encoded); }

std::string joinPath(const std::vector<std::string> &path) {
  std::string out;
  for (size_t index = 0; index < path.size(); index++) {
    if (index) out += ".";
    out += path[index];
  }
  return out;
}

std::vector<std::string> pathsOf(const cn::Outcome &outcome, cn::DiagnosticKind kind) {
  std::vector<std::string> out;
  for (const auto &diagnostic : outcome.diagnostics) {
    if (diagnostic.kind == kind) out.push_back(joinPath(diagnostic.path));
  }
  return out;
}

std::vector<std::string> pathPairs(const cn::Outcome &outcome) {
  std::vector<std::string> out;
  for (const auto &diagnostic : outcome.diagnostics) {
    out.push_back(std::string(cn::toString(diagnostic.kind)) + ":" + joinPath(diagnostic.path));
  }
  return out;
}

bool hasPath(const Json &root, std::initializer_list<std::string_view> keys) {
  const Json *current = &root;
  for (const auto key : keys) {
    if (!current->is_object()) return false;
    const auto found = current->find(std::string(key));
    if (found == current->end()) return false;
    current = &*found;
  }
  return true;
}

const Json &atPath(const Json &root, std::initializer_list<std::string_view> keys) {
  const Json *current = &root;
  for (const auto key : keys) current = &current->at(std::string(key));
  return *current;
}

}  // namespace

TEST_CASE("accepts tool.use without losing statement order", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "experimental": {
      "policies": [
        {"action": "tool.use", "effect": "deny", "resource": "shell:*"},
        {"action": "tool.use", "effect": "allow", "resource": "shell:git *"},
        {"action": "tool.use", "effect": "deny", "resource": "shell:git push *"}
      ]
    }
  })");
  REQUIRE(result.normalized);
  CHECK(result.diagnostics.empty());
  const Json expected = Json::parse(R"([
    {"action": "tool.use", "effect": "deny", "resource": "shell:*"},
    {"action": "tool.use", "effect": "allow", "resource": "shell:git *"},
    {"action": "tool.use", "effect": "deny", "resource": "shell:git push *"}
  ])");
  CHECK(plain(result).at("policies") == expected);
}

TEST_CASE("drops unsupported policy actions without losing supported policies", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "experimental": {
      "policies": [
        {"action": "permission", "effect": "allow", "resource": "*"},
        {"action": "tool.use", "effect": "deny", "resource": "shell:*"},
        {"action": "future.use", "effect": "deny", "resource": "*"}
      ]
    }
  })");
  const Json expected = Json::parse(R"([{"action": "tool.use", "effect": "deny", "resource": "shell:*"}])");
  CHECK(plain(result).at("policies") == expected);
  CHECK(pathsOf(result, cn::DiagnosticKind::invalid) ==
        std::vector<std::string>{"experimental.policies.0", "experimental.policies.2"});
}

TEST_CASE("rejects every non-object root with one root diagnostic", "[config-normalize]") {
  for (const char *input : {"null", "[]", "\"config\"", "true", "1"}) {
    const cn::Outcome result = normalizeText(input);
    CHECK_FALSE(result.normalized);
    CHECK(result.encoded.empty());
    REQUIRE(result.diagnostics.size() == 1);
    const auto &diagnostic = result.diagnostics.front();
    CHECK(diagnostic.kind == cn::DiagnosticKind::invalid);
    CHECK(diagnostic.path == std::vector<std::string>{"$"});
    CHECK(diagnostic.message == "rejected configuration because its root is not an object");
  }
}

TEST_CASE("keeps unrelated native fields when a legacy field is present", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "snapshot": false,
    "agents": {"reviewer": {"system": "Use V2"}}
  })");
  const auto decoded = decodeValue<config::Info>(plain(result));
  REQUIRE(decoded.snapshots.has_value());
  CHECK(*decoded.snapshots == false);
  REQUIRE(decoded.agents.has_value());
  const auto reviewer = decoded.agents->find("reviewer");
  REQUIRE(reviewer != decoded.agents->end());
  REQUIRE(reviewer->second.system.has_value());
  CHECK(*reviewer->second.system == "Use V2");
}

TEST_CASE("canonicalizes transformed native values through decode then encode", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "warming": {"interval": "4 minutes", "duration": "30 minutes"}
  })");
  const Json expected = Json::parse(R"({"interval": "240000 millis", "duration": "1800000 millis"})");
  CHECK(plain(result).at("warming") == expected);
  const auto decoding = decode<config::Info>(plain(result));
  REQUIRE(decoding.hasValue());
  REQUIRE(decoding.value().warming.has_value());
  const auto *warming = std::get_if<config::warming::Info>(&*decoding.value().warming);
  REQUIRE(warming != nullptr);
  REQUIRE(warming->interval.has_value());
  CHECK(*warming->interval == "240000 millis");
  REQUIRE(warming->duration.has_value());
  CHECK(*warming->duration == "1800000 millis");
}

TEST_CASE("preserves arbitrary JSON-round-tripped native configuration", "[config-normalize]") {
  const Json source = Json::parse(R"({
    "$schema": "https://opencode.ai/config.json",
    "model": {"providerID": "anthropic", "model": "claude", "variant": "high"},
    "default_agent": "build",
    "update": "notify",
    "share": "auto",
    "snapshots": false,
    "username": "user",
    "timezone": "UTC",
    "automations": true,
    "references": {"docs": {"path": "../docs"}},
    "commands": {"review": {"template": "review"}},
    "agents": {"reviewer": {"system": "Review", "mode": "subagent", "steps": 5}},
    "providers": {
      "demo": {
        "name": "Demo",
        "models": {
          "demo": {
            "name": "Demo",
            "capabilities": {"input": ["text"], "output": ["text"]}
          }
        }
      }
    },
    "permissions": [{"action": "read", "resource": "*", "effect": "allow"}],
    "plugins": [{"package": "@acme/plugin", "options": {}}],
    "skills": ["./skills"],
    "mcp": {"servers": {"local": {"type": "local", "command": ["local"]}}},
    "compaction": {"auto": true, "keep": {"tokens": 1000}, "buffer": "20%"},
    "policies": [{"action": "provider.use", "resource": "*", "effect": "deny"}],
    "experimental": {
      "todo": true,
      "image_generate": {"model": {"providerID": "openai", "model": "gpt-image-2"}}
    },
    "watcher": {"ignore": ["node_modules"]},
    "formatter": {"prettier": {"command": ["prettier"]}},
    "lsp": {"typescript": {"command": ["tsserver"]}},
    "instructions": ["AGENTS.md"],
    "tool_output": {"max_lines": 100},
    "warming": {"interval": "auto", "duration": "3600000 millis"}
  })");
  const auto before = decode<config::Info>(source);
  REQUIRE(before.hasValue());
  const Json encoded = encode(before.value());
  const cn::Outcome result = normalizeText(encoded.dump());
  REQUIRE(result.normalized);
  const auto after = decode<config::Info>(plain(result));
  REQUIRE(after.hasValue());
  CHECK(after.value() == before.value());
}

TEST_CASE("merges named maps by entry and gives valid native entries precedence", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "reference": {"legacy": {"path": "../legacy"}, "duplicate": {"path": "../old"}},
    "references": {"native": {"path": "../native"}, "duplicate": {"path": "../new"}},
    "command": {"legacy": {"template": "legacy"}, "duplicate": {"template": "old"}},
    "commands": {"native": {"template": "native"}, "duplicate": {"template": "new"}}
  })");
  const Json references = Json::parse(
      R"({"legacy": {"path": "../legacy"}, "native": {"path": "../native"}, "duplicate": {"path": "../new"}})");
  const Json commands = Json::parse(
      R"({"legacy": {"template": "legacy"}, "native": {"template": "native"}, "duplicate": {"template": "new"}})");
  CHECK(plain(result).at("references") == references);
  CHECK(plain(result).at("commands") == commands);
  CHECK(pathsOf(result, cn::DiagnosticKind::conflict) ==
        std::vector<std::string>{"references.duplicate", "commands.duplicate"});
}

TEST_CASE("does not report canonical-equal duplicates as conflicts", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "snapshot": false,
    "snapshots": false,
    "reference": {"docs": {"path": "../docs"}},
    "references": {"docs": {"path": "../docs"}},
    "agent": {"reviewer": {"prompt": "same"}},
    "agents": {"reviewer": {"system": "same"}},
    "provider": {"custom": {"name": "same"}},
    "providers": {"custom": {"name": "same"}},
    "compaction": {"preserve_recent_tokens": 1000, "keep": {"tokens": 1000}}
  })");
  CHECK(pathsOf(result, cn::DiagnosticKind::conflict).empty());
}

TEST_CASE("uses agent then mode then native agent precedence", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "agent": {"reviewer": {"prompt": "agent"}, "agentOnly": {"prompt": "agent-only"}},
    "mode": {"reviewer": {"prompt": "mode"}, "modeOnly": {"prompt": "mode-only"}},
    "agents": {"reviewer": {"system": "native"}, "nativeOnly": {"system": "native-only"}}
  })");
  const Json expected = Json::parse(R"({
    "reviewer": {"system": "native"},
    "agentOnly": {"system": "agent-only"},
    "modeOnly": {"system": "mode-only", "mode": "primary"},
    "nativeOnly": {"system": "native-only"}
  })");
  CHECK(plain(result).at("agents") == expected);
  CHECK(pathsOf(result, cn::DiagnosticKind::conflict) ==
        std::vector<std::string>{"agents.reviewer", "agents.reviewer"});
  CHECK(decodeValue<config::Info>(plain(result)).agents.has_value());
}

TEST_CASE("renames legacy provider IDs in the top-level model", "[config-normalize]") {
  const cn::Outcome legacy = normalizeText(R"({"model": "google-vertex-anthropic/claude#high"})");
  CHECK(plain(legacy).at("model") ==
        Json::parse(R"({"providerID": "google-vertex", "model": "claude", "variant": "high"})"));
  const cn::Outcome object =
      normalizeText(R"({"model": {"providerID": "azure-cognitive-services", "model": "deployment"}})");
  CHECK(plain(object).at("model") == Json::parse(R"({"providerID": "azure", "model": "deployment"})"));
  const cn::Outcome plainModel = normalizeText(R"({"model": "anthropic/claude"})");
  CHECK(plain(plainModel).at("model") == Json::parse(R"({"providerID": "anthropic", "model": "claude"})"));
}

TEST_CASE("keeps an inline variant in legacy model references", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "small_model": "anthropic/claude-haiku-4-5#low",
    "agent": {"reviewer": {"model": "anthropic/claude#high", "variant": "low"}},
    "command": {"review": {"template": "review", "model": "anthropic/claude#high"}}
  })");
  const Json agents = Json::parse(R"({
    "reviewer": {"model": {"providerID": "anthropic", "model": "claude", "variant": "high"}},
    "title": {"model": {"providerID": "anthropic", "model": "claude-haiku-4-5", "variant": "low"}}
  })");
  const Json commands = Json::parse(
      R"({"review": {"template": "review", "model": {"providerID": "anthropic", "model": "claude", "variant": "high"}}})");
  CHECK(plain(result).at("agents") == agents);
  CHECK(plain(result).at("commands") == commands);
  CHECK(result.diagnostics.empty());
}

TEST_CASE("migrates the legacy small model to the title agent", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({"small_model": "anthropic/claude-haiku-4-5"})");
  const Json expected = Json::parse(
      R"({"title": {"model": {"providerID": "anthropic", "model": "claude-haiku-4-5"}}})");
  CHECK(plain(result).at("agents") == expected);
  CHECK(result.diagnostics.empty());
}

TEST_CASE("merges the legacy small model with the title agent", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "small_model": "anthropic/claude-haiku-4-5",
    "agent": {"title": {"prompt": "Custom title prompt"}}
  })");
  const Json expected = Json::parse(R"({
    "title": {
      "model": {"providerID": "anthropic", "model": "claude-haiku-4-5"},
      "system": "Custom title prompt"
    }
  })");
  CHECK(plain(result).at("agents") == expected);
  CHECK(result.diagnostics.empty());
}

TEST_CASE("omits an invalid legacy small model without exposing its value", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({"small_model": "do-not-log-this-value"})");
  CHECK_FALSE(plain(result).contains("agents"));
  REQUIRE(result.diagnostics.size() == 1);
  CHECK(result.diagnostics.front().kind == cn::DiagnosticKind::unsupported);
  CHECK(result.diagnostics.front().path == std::vector<std::string>{"small_model"});
  CHECK(Json(result.diagnostics.front().path).dump().find("do-not-log-this-value") == std::string::npos);
  CHECK(result.diagnostics.front().message.find("do-not-log-this-value") == std::string::npos);
}

TEST_CASE("recovers malformed named entries and retains a valid legacy collision", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "command": {"fallback": {"template": "legacy"}},
    "commands": {
      "fallback": {"template": 1},
      "valid": {"template": "native"},
      "invalid": {"template": false}
    },
    "providers": {
      "valid": {"name": "Valid"},
      "invalid": {"env": [1]}
    }
  })");
  CHECK(plain(result).at("commands") ==
        Json::parse(R"({"fallback": {"template": "legacy"}, "valid": {"template": "native"}})"));
  CHECK(plain(result).at("providers") == Json::parse(R"({"valid": {"name": "Valid"}})"));
  CHECK(pathsOf(result, cn::DiagnosticKind::invalid) ==
        std::vector<std::string>{"commands.fallback", "commands.invalid", "providers.invalid"});
}

TEST_CASE("accepts partial model capabilities without reporting a diagnostic", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "providers": {
      "demo": {
        "name": "Demo",
        "models": {
          "demo": {
            "name": "Demo",
            "capabilities": {"input": ["text"], "output": ["text"]}
          }
        }
      }
    }
  })");
  CHECK(result.diagnostics.empty());
  const Json expected = Json::parse(R"({
    "demo": {
      "name": "Demo",
      "models": {
        "demo": {
          "name": "Demo",
          "capabilities": {"input": ["text"], "output": ["text"]}
        }
      }
    }
  })");
  CHECK(plain(result).at("providers") == expected);
}

TEST_CASE("uses a valid retired provider alias when the canonical legacy entry is malformed",
          "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "provider": {
      "azure-cognitive-services": {"models": {"deployment": {}}},
      "azure": {"env": [1]}
    }
  })");
  const Json providers = plain(result).at("providers");
  REQUIRE(hasPath(providers, {"azure", "models", "deployment"}));
  CHECK(pathsOf(result, cn::DiagnosticKind::invalid) == std::vector<std::string>{"provider.azure"});
}

TEST_CASE("preserves permission source order and appends native rules", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "tools": {"bash": true, "write": false},
    "permission": {"read": "allow", "custom": {"first": "deny", "second": "ask"}, "task": "allow"},
    "permissions": [{"action": "native", "resource": "*", "effect": "deny"}]
  })");
  const Json expected = Json::parse(R"([
    {"action": "shell", "resource": "*", "effect": "allow"},
    {"action": "edit", "resource": "*", "effect": "deny"},
    {"action": "read", "resource": "*", "effect": "allow"},
    {"action": "custom", "resource": "first", "effect": "deny"},
    {"action": "custom", "resource": "second", "effect": "ask"},
    {"action": "subagent", "resource": "*", "effect": "allow"},
    {"action": "native", "resource": "*", "effect": "deny"}
  ])");
  CHECK(plain(result).at("permissions") == expected);
}

TEST_CASE("maps the media tools' old experimental names in native rules", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "permissions": [{"action": "experimental_image_generate", "resource": "*", "effect": "deny"}],
    "agents": {
      "build": {
        "permissions": [{"action": "experimental_video_generate", "resource": "*", "effect": "deny"}]
      }
    }
  })");
  const Json encoded = plain(result);
  CHECK(encoded.at("permissions") ==
        Json::parse(R"([{"action": "generate_image", "resource": "*", "effect": "deny"}])"));
  CHECK(encoded.at("agents").at("build").at("permissions") ==
        Json::parse(R"([{"action": "generate_video", "resource": "*", "effect": "deny"}])"));
}

TEST_CASE("preserves legacy agent permission source order", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "agent": {
      "build": {
        "tools": {"write": false, "read": true},
        "permission": {"*": "allow", "bash": "ask", "custom": "deny", "edit": "allow"}
      }
    }
  })");
  const Json expected = Json::parse(R"([
    {"action": "edit", "resource": "*", "effect": "allow"},
    {"action": "read", "resource": "*", "effect": "allow"},
    {"action": "*", "resource": "*", "effect": "allow"},
    {"action": "shell", "resource": "*", "effect": "ask"},
    {"action": "custom", "resource": "*", "effect": "deny"}
  ])");
  CHECK(plain(result).at("agents").at("build").at("permissions") == expected);
}

TEST_CASE("preserves legacy mode permission source order", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "mode": {
      "build": {
        "tools": {"write": false, "read": true},
        "permission": {"*": "allow", "bash": "ask", "custom": "deny", "edit": "allow"}
      }
    }
  })");
  const Json expected = Json::parse(R"([
    {"action": "edit", "resource": "*", "effect": "allow"},
    {"action": "read", "resource": "*", "effect": "allow"},
    {"action": "*", "resource": "*", "effect": "allow"},
    {"action": "shell", "resource": "*", "effect": "ask"},
    {"action": "custom", "resource": "*", "effect": "deny"}
  ])");
  CHECK(plain(result).at("agents").at("build").at("permissions") == expected);
}

TEST_CASE("redacts permission resource keys from invalid diagnostics", "[config-normalize]") {
  const cn::Outcome result =
      normalizeText(R"({"permission": {"bash": {"curl -H Authorization:Bearer TOPSECRET *": "bogus"}}})");
  REQUIRE(result.diagnostics.size() == 1);
  CHECK(result.diagnostics.front().kind == cn::DiagnosticKind::invalid);
  CHECK(result.diagnostics.front().path == std::vector<std::string>{"permission", "bash", "0"});
  CHECK(result.diagnostics.front().message == "skipped malformed recognized value");
  CHECK(result.diagnostics.front().message.find("TOPSECRET") == std::string::npos);
}

TEST_CASE("recovers list items for skills, instructions, and permissions", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "skills": {"paths": ["./skills", 1], "urls": [false, "https://example.com/skills"]},
    "instructions": ["one", 2, "three"],
    "permissions": [
      {"action": "read", "resource": "*", "effect": "allow"},
      {"action": "read", "resource": "*", "effect": "invalid"}
    ]
  })");
  const Json encoded = plain(result);
  CHECK(encoded.at("skills") == Json::parse(R"(["./skills", "https://example.com/skills"])"));
  CHECK(encoded.at("instructions") == Json::parse(R"(["one", "three"])"));
  CHECK(encoded.at("permissions") == Json::parse(R"([{"action": "read", "resource": "*", "effect": "allow"}])"));
  CHECK(pathsOf(result, cn::DiagnosticKind::invalid).size() == 4);
}

TEST_CASE("omits malformed collection roots instead of synthesizing empty values", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "commands": [],
    "providers": "invalid",
    "references": false,
    "agents": 1,
    "permissions": {},
    "instructions": {}
  })");
  CHECK(plain(result) == Json::object());
  CHECK(pathsOf(result, cn::DiagnosticKind::invalid) ==
        std::vector<std::string>{"references", "commands", "agents", "providers", "permissions", "instructions"});
}

TEST_CASE("omits all-invalid formatter and LSP maps while preserving explicit empty maps",
          "[config-normalize]") {
  const cn::Outcome invalid = normalizeText(R"({
    "formatter": {"prettier": {"command": [1]}},
    "lsp": {"typescript": {"command": [1]}}
  })");
  CHECK_FALSE(plain(invalid).contains("formatter"));
  CHECK_FALSE(plain(invalid).contains("lsp"));
  CHECK(pathsOf(invalid, cn::DiagnosticKind::invalid) ==
        std::vector<std::string>{"formatter.prettier", "lsp.typescript"});
  const cn::Outcome empty = normalizeText(R"({"formatter": {}, "lsp": {}})");
  CHECK(plain(empty).at("formatter") == Json::object());
  CHECK(plain(empty).at("lsp") == Json::object());
}

TEST_CASE("combines legacy and native MCP servers and merges timeout leaves", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "experimental": {"mcp_timeout": 5000},
    "mcp": {
      "legacy": {"type": "local", "command": ["legacy"]},
      "duplicate": {"type": "remote", "url": "https://legacy.example.com"},
      "servers": {
        "native": {"type": "local", "command": ["native"]},
        "duplicate": {"type": "remote", "url": "https://native.example.com"},
        "invalid": {"type": "local", "command": [1]}
      },
      "timeout": {"startup": 1000, "catalog": 6000}
    }
  })");
  const Json expected = Json::parse(R"({
    "timeout": {"catalog": 6000, "execution": 5000, "startup": 1000},
    "servers": {
      "legacy": {"type": "local", "command": ["legacy"]},
      "duplicate": {"type": "remote", "url": "https://native.example.com"},
      "native": {"type": "local", "command": ["native"]}
    }
  })");
  CHECK(plain(result).at("mcp") == expected);
  CHECK(pathsOf(result, cn::DiagnosticKind::conflict) ==
        std::vector<std::string>{"mcp.timeout.catalog", "mcp.servers.duplicate"});
  CHECK(pathsOf(result, cn::DiagnosticKind::invalid) == std::vector<std::string>{"mcp.servers.invalid"});
}

TEST_CASE("preserves codemode false for legacy local MCP servers", "[config-normalize]") {
  const cn::Outcome result =
      normalizeText(R"({"mcp": {"example": {"type": "local", "command": ["example"], "codemode": false}}})");
  CHECK(result.diagnostics.empty());
  const auto decoded = decode<config::Info>(plain(result));
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().mcp.has_value());
  REQUIRE(decoded.value().mcp->servers.has_value());
  const auto server = decoded.value().mcp->servers->find("example");
  REQUIRE(server != decoded.value().mcp->servers->end());
  const auto *local = std::get_if<mcp::LocalConfig>(&server->second);
  REQUIRE(local != nullptr);
  REQUIRE(local->codemode.has_value());
  CHECK(*local->codemode == false);
}

TEST_CASE("preserves codemode false for legacy remote MCP servers", "[config-normalize]") {
  const cn::Outcome result = normalizeText(
      R"({"mcp": {"example": {"type": "remote", "url": "https://example.com/mcp", "codemode": false}}})");
  CHECK(result.diagnostics.empty());
  const auto decoded = decode<config::Info>(plain(result));
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().mcp.has_value());
  REQUIRE(decoded.value().mcp->servers.has_value());
  const auto server = decoded.value().mcp->servers->find("example");
  REQUIRE(server != decoded.value().mcp->servers->end());
  const auto *remote = std::get_if<mcp::RemoteConfig>(&server->second);
  REQUIRE(remote != nullptr);
  REQUIRE(remote->codemode.has_value());
  CHECK(*remote->codemode == false);
}

TEST_CASE("leaves codemode unset for legacy local MCP servers when omitted", "[config-normalize]") {
  const cn::Outcome result =
      normalizeText(R"({"mcp": {"example": {"type": "local", "command": ["example"]}}})");
  CHECK(result.diagnostics.empty());
  const auto decoded = decode<config::Info>(plain(result));
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().mcp.has_value());
  REQUIRE(decoded.value().mcp->servers.has_value());
  const auto server = decoded.value().mcp->servers->find("example");
  REQUIRE(server != decoded.value().mcp->servers->end());
  const auto *local = std::get_if<mcp::LocalConfig>(&server->second);
  REQUIRE(local != nullptr);
  CHECK_FALSE(local->codemode.has_value());
}

TEST_CASE("leaves codemode unset for legacy remote MCP servers when omitted", "[config-normalize]") {
  const cn::Outcome result =
      normalizeText(R"({"mcp": {"example": {"type": "remote", "url": "https://example.com/mcp"}}})");
  CHECK(result.diagnostics.empty());
  const auto decoded = decode<config::Info>(plain(result));
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().mcp.has_value());
  REQUIRE(decoded.value().mcp->servers.has_value());
  const auto server = decoded.value().mcp->servers->find("example");
  REQUIRE(server != decoded.value().mcp->servers->end());
  const auto *remote = std::get_if<mcp::RemoteConfig>(&server->second);
  REQUIRE(remote != nullptr);
  CHECK_FALSE(remote->codemode.has_value());
}

TEST_CASE("preserves protocol for legacy local MCP servers", "[config-normalize]") {
  const cn::Outcome result = normalizeText(
      R"({"mcp": {"example": {"type": "local", "command": ["example"], "protocol": "legacy"}}})");
  CHECK(result.diagnostics.empty());
  const auto decoded = decode<config::Info>(plain(result));
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().mcp.has_value());
  REQUIRE(decoded.value().mcp->servers.has_value());
  const auto server = decoded.value().mcp->servers->find("example");
  REQUIRE(server != decoded.value().mcp->servers->end());
  const auto *local = std::get_if<mcp::LocalConfig>(&server->second);
  REQUIRE(local != nullptr);
  REQUIRE(local->protocol.has_value());
  CHECK(*local->protocol == mcp::Protocol::legacy);
}

TEST_CASE("preserves protocol for legacy remote MCP servers", "[config-normalize]") {
  const cn::Outcome result = normalizeText(
      R"({"mcp": {"example": {"type": "remote", "url": "https://example.com/mcp", "protocol": "legacy"}}})");
  CHECK(result.diagnostics.empty());
  const auto decoded = decode<config::Info>(plain(result));
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().mcp.has_value());
  REQUIRE(decoded.value().mcp->servers.has_value());
  const auto server = decoded.value().mcp->servers->find("example");
  REQUIRE(server != decoded.value().mcp->servers->end());
  const auto *remote = std::get_if<mcp::RemoteConfig>(&server->second);
  REQUIRE(remote != nullptr);
  REQUIRE(remote->protocol.has_value());
  CHECK(*remote->protocol == mcp::Protocol::legacy);
}

TEST_CASE("reads snake_case oauth keys on legacy remote MCP servers (#55335)", "[config-normalize]") {
  const cn::Outcome first = normalizeText(R"({
    "mcp": {
      "example": {
        "type": "remote",
        "url": "https://example.com/mcp",
        "oauth": {
          "client_id": "client",
          "client_secret": "secret",
          "callback_port": 19876,
          "redirect_uri": "http://127.0.0.1/cb"
        }
      }
    }
  })");
  const auto decoded = decode<config::Info>(plain(first));
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().mcp.has_value());
  REQUIRE(decoded.value().mcp->servers.has_value());
  const auto server = decoded.value().mcp->servers->find("example");
  REQUIRE(server != decoded.value().mcp->servers->end());
  const auto *remote = std::get_if<mcp::RemoteConfig>(&server->second);
  REQUIRE(remote != nullptr);
  REQUIRE(remote->oauth.has_value());
  const auto *oauth = std::get_if<mcp::OAuthConfig>(&*remote->oauth);
  REQUIRE(oauth != nullptr);
  CHECK(oauth->client_id == "client");
  CHECK(oauth->client_secret == "secret");
  CHECK(oauth->callback_port == 19876);
  CHECK(oauth->redirect_uri == "http://127.0.0.1/cb");

  const cn::Outcome second = normalizeText(R"({
    "mcp": {
      "example": {
        "type": "remote",
        "url": "https://example.com/mcp",
        "oauth": {"clientId": "camel", "client_id": "snake"}
      }
    }
  })");
  const auto decodedSecond = decode<config::Info>(plain(second));
  REQUIRE(decodedSecond.hasValue());
  REQUIRE(decodedSecond.value().mcp.has_value());
  REQUIRE(decodedSecond.value().mcp->servers.has_value());
  const auto secondServer = decodedSecond.value().mcp->servers->find("example");
  REQUIRE(secondServer != decodedSecond.value().mcp->servers->end());
  const auto *secondRemote = std::get_if<mcp::RemoteConfig>(&secondServer->second);
  REQUIRE(secondRemote != nullptr);
  REQUIRE(secondRemote->oauth.has_value());
  const auto *secondOAuth = std::get_if<mcp::OAuthConfig>(&*secondRemote->oauth);
  REQUIRE(secondOAuth != nullptr);
  CHECK(secondOAuth->client_id == "camel");
}

TEST_CASE("expands numeric MCP timeouts to every phase", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "mcp": {
      "timeout": 4000,
      "servers": {
        "local": {"type": "local", "command": ["local"], "timeout": 6000},
        "remote": {"type": "remote", "url": "https://remote.example.com", "timeout": 8000},
        "structured": {"type": "local", "command": ["structured"], "timeout": {"catalog": 9000}},
        "invalid": {"type": "local", "command": ["invalid"], "timeout": -1}
      }
    }
  })");
  const Json expected = Json::parse(R"({
    "timeout": {"startup": 4000, "catalog": 4000, "execution": 4000},
    "servers": {
      "local": {
        "type": "local",
        "command": ["local"],
        "timeout": {"startup": 6000, "catalog": 6000, "execution": 6000}
      },
      "remote": {
        "type": "remote",
        "url": "https://remote.example.com",
        "timeout": {"startup": 8000, "catalog": 8000, "execution": 8000}
      },
      "structured": {
        "type": "local",
        "command": ["structured"],
        "timeout": {"catalog": 9000}
      }
    }
  })");
  CHECK(plain(result).at("mcp") == expected);
  CHECK(pathPairs(result) == std::vector<std::string>{"invalid:mcp.servers.invalid"});
}

TEST_CASE("uses raw MCP discriminators for reserved server names", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "mcp": {
      "servers": {"type": "local", "command": ["reserved-servers"]},
      "timeout": {"type": "remote", "url": "https://reserved.example.com"}
    }
  })");
  const Json expectedServers = Json::parse(R"({
    "servers": {"type": "local", "command": ["reserved-servers"]},
    "timeout": {"type": "remote", "url": "https://reserved.example.com"}
  })");
  CHECK(plain(result).at("mcp").at("servers") == expectedServers);

  const cn::Outcome enabledOnly =
      normalizeText(R"({"mcp": {"servers": {"enabled": true}, "timeout": {"enabled": false}}})");
  CHECK_FALSE(plain(enabledOnly).contains("mcp"));
  CHECK(pathPairs(enabledOnly) ==
        std::vector<std::string>{"unsupported:mcp.servers", "unsupported:mcp.timeout"});
}

TEST_CASE("normalizes MCP timeout fields in schema order with per-leaf recovery", "[config-normalize]") {
  const cn::Outcome result =
      normalizeText(R"({"mcp": {"timeout": {"execution": 3000, "startup": "invalid", "catalog": 2000}}})");
  CHECK(plain(result).at("mcp") == Json::parse(R"({"timeout": {"catalog": 2000, "execution": 3000}})"));
  CHECK(pathPairs(result) == std::vector<std::string>{"invalid:mcp.timeout.startup"});
  CHECK_FALSE(plain(normalizeText(R"({"mcp": {"timeout": {}}})")).contains("mcp"));
  const cn::Outcome unknown = normalizeText(R"({"mcp": {"timeout": {"unknown": 1000}}})");
  CHECK_FALSE(plain(unknown).contains("mcp"));
  CHECK(pathPairs(unknown) == std::vector<std::string>{"invalid:mcp.timeout"});
}

TEST_CASE("merges bounded compaction leaves and omits unsupported leaves", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "compaction": {
      "auto": false,
      "preserve_recent_tokens": 1000,
      "keep": {"tokens": 2000},
      "reserved": 3000,
      "buffer": 4000,
      "tail_turns": 2,
      "prune": true
    }
  })");
  CHECK(plain(result).at("compaction") ==
        Json::parse(R"({"auto": false, "keep": {"tokens": 2000}, "buffer": 4000})"));
  CHECK(pathPairs(result) == std::vector<std::string>{"unsupported:compaction.tail_turns",
                                                      "unsupported:compaction.prune",
                                                      "conflict:compaction.keep.tokens",
                                                      "conflict:compaction.buffer"});
  CHECK(plain(normalizeText(R"({"compaction": {"buffer": "12.5%"}})")).at("compaction") ==
        Json::parse(R"({"buffer": "12.5%"})"));
  for (const char *buffer : {"0%", "100%", "150%"}) {
    const std::string input = std::string(R"({"compaction": {"buffer": ")") + buffer + R"("}})";
    const cn::Outcome invalid = normalizeText(input);
    CHECK_FALSE(plain(invalid).contains("compaction"));
    CHECK(pathPairs(invalid) == std::vector<std::string>{"invalid:compaction.buffer"});
  }
}

TEST_CASE("distinguishes empty, mixed, and wholly malformed enabled provider lists", "[config-normalize]") {
  CHECK(plain(normalizeText(R"({"enabled_providers": []})")).at("policies") ==
        Json::parse(R"([{"action": "provider.use", "resource": "*", "effect": "deny"}])"));
  CHECK(plain(normalizeText(R"({"enabled_providers": [1, "anthropic", false]})")).at("policies") ==
        Json::parse(R"([
          {"action": "provider.use", "resource": "*", "effect": "deny"},
          {"action": "provider.use", "resource": "anthropic", "effect": "allow"}
        ])"));
  CHECK_FALSE(plain(normalizeText(R"({"enabled_providers": [1, false]})")).contains("policies"));
  CHECK_FALSE(plain(normalizeText(R"({"enabled_providers": "anthropic"})")).contains("policies"));
}

TEST_CASE("merges migrated, experimental, and native policies in order", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "enabled_providers": ["anthropic"],
    "disabled_providers": ["openai"],
    "policies": [{"action": "provider.use", "resource": "native", "effect": "deny"}],
    "experimental": {
      "portable_shell_scanner": true,
      "todo": true,
      "media_blob": true,
      "part_rows": true,
      "image_generate": {"model": "openai/gpt-image-2"},
      "subagent_depth": 0,
      "location_idle_timeout": "2 hours",
      "policies": [{"action": "provider.use", "resource": "custom", "effect": "allow"}]
    }
  })");
  const Json encoded = plain(result);
  const Json experimental = Json::parse(R"({
    "portable_shell_scanner": true,
    "todo": true,
    "media_blob": true,
    "part_rows": true,
    "image_generate": {"model": {"providerID": "openai", "model": "gpt-image-2"}},
    "subagent_depth": 0,
    "location_idle_timeout": "7200000 millis"
  })");
  CHECK(encoded.at("experimental") == experimental);
  CHECK(encoded.at("policies") == Json::parse(R"([
    {"action": "provider.use", "resource": "*", "effect": "deny"},
    {"action": "provider.use", "resource": "anthropic", "effect": "allow"},
    {"action": "provider.use", "resource": "openai", "effect": "deny"},
    {"action": "provider.use", "resource": "custom", "effect": "allow"},
    {"action": "provider.use", "resource": "native", "effect": "deny"}
  ])"));
}

TEST_CASE("normalizes the image_generate setting", "[config-normalize]") {
  const std::vector<std::pair<std::string, std::string>> valid = {
      {"true", "true"},
      {"false", "false"},
      {"{}", "{}"},
      {R"({"model": "openai/gpt-image-2#hd"})",
       R"({"model": {"providerID": "openai", "model": "gpt-image-2", "variant": "hd"}})"},
  };
  for (const auto &[value, expected] : valid) {
    const cn::Outcome result =
        normalizeText(std::string(R"({"experimental": {"image_generate": )") + value + "}}");
    CHECK(plain(result).at("experimental") ==
          Json(Json::parse(std::string(R"({"image_generate": )") + expected + "}")));
  }
  for (const char *value : {"\"openai/gpt-image-2\"", "1", R"({"model": "no-slash"})", R"({"model": 1})"}) {
    const cn::Outcome result =
        normalizeText(std::string(R"({"experimental": {"image_generate": )") + value + "}}");
    CHECK_FALSE(plain(result).contains("experimental"));
    CHECK(pathPairs(result) == std::vector<std::string>{"invalid:experimental.image_generate"});
  }
}

TEST_CASE("normalizes flag booleans and keeps automations at the top level", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "automations": false,
    "experimental": {
      "todo": true,
      "media_blob": false,
      "artifacts": "yes",
      "full_codemode": true,
      "automations": false,
      "schedules": false
    }
  })");
  const Json encoded = plain(result);
  CHECK(encoded.at("automations") == false);
  CHECK(encoded.at("experimental") ==
        Json::parse(R"({"todo": true, "media_blob": false, "full_codemode": true})"));
  CHECK(pathPairs(result) == std::vector<std::string>{"removed:experimental.automations",
                                                      "removed:experimental.schedules",
                                                      "invalid:experimental.artifacts"});
  CHECK(plain(normalizeText(R"({"experimental": {"automations": false, "schedules": false}})")) == Json::object());
}

TEST_CASE("accepts deprecated codemode_vm and ignores retired codemodeVm without diagnostics",
          "[config-normalize]") {
  const cn::Outcome result =
      normalizeText(R"({"experimental": {"codemode_vm": true, "codemodeVm": false}})");
  CHECK(plain(result).at("experimental") == Json::parse(R"({"codemode_vm": true})"));
  CHECK(result.diagnostics.empty());
}

TEST_CASE("passes experimental.all_flags through as a boolean", "[config-normalize]") {
  CHECK(plain(normalizeText(R"({"experimental": {"all_flags": true}})")).at("experimental") ==
        Json::parse(R"({"all_flags": true})"));
  CHECK(plain(normalizeText(R"({"experimental": {"all_flags": false}})")).at("experimental") ==
        Json::parse(R"({"all_flags": false})"));
  const cn::Outcome invalid = normalizeText(R"({"experimental": {"all_flags": "yes"}})");
  CHECK_FALSE(plain(invalid).contains("experimental"));
  CHECK(pathPairs(invalid) == std::vector<std::string>{"invalid:experimental.all_flags"});
}

TEST_CASE("never emits experimental policies", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "experimental": {
      "policies": [{"action": "provider.use", "resource": "*", "effect": "deny"}]
    }
  })");
  CHECK(plain(result) ==
        Json::parse(R"({"policies": [{"action": "provider.use", "resource": "*", "effect": "deny"}]})"));
}

TEST_CASE("converts legacy prefixed integration.use statements from config and MDM files",
          "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "policies": [
      {"action": "integration.use", "resource": "mcp:github", "effect": "deny"},
      {"action": "integration.use", "resource": "*", "effect": "deny"}
    ]
  })");
  CHECK(plain(result).at("policies") == Json::parse(R"([
    {"action": "mcp.use", "resource": "github", "effect": "deny"},
    {"action": "integration.use", "resource": "*", "effect": "deny"}
  ])"));
}

TEST_CASE("reports unsupported legacy settings without including their values", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "logLevel": "DEBUG",
    "agent": {"reviewer": {"name": "do-not-log-this-value", "prompt": "review"}},
    "provider": {
      "custom": {
        "id": "do-not-log-this-value",
        "whitelist": ["model"],
        "models": {
          "model": {
            "release_date": "do-not-log-this-value",
            "status": "active",
            "interleaved": true
          }
        }
      }
    },
    "experimental": {"openTelemetry": true}
  })");
  CHECK(pathsOf(result, cn::DiagnosticKind::unsupported) ==
        std::vector<std::string>{"logLevel",
                                 "agent.reviewer.name",
                                 "provider.custom.id",
                                 "provider.custom.whitelist",
                                 "provider.custom.models.model.release_date",
                                 "provider.custom.models.model.status",
                                 "provider.custom.models.model.interleaved",
                                 "experimental.openTelemetry"});
  CHECK(Json(result.diagnostics.front().path).dump().find("do-not-log-this-value") == std::string::npos);
  for (const auto &diagnostic : result.diagnostics) {
    CHECK(diagnostic.message.find("do-not-log-this-value") == std::string::npos);
  }
}

TEST_CASE("diagnoses unsupported legacy model selections without dropping their entries",
          "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "command": {
      "invalidModel": {"template": "one", "model": "invalid"},
      "invalidVariant": {"template": "two", "model": "anthropic/model", "variant": "bad#variant"},
      "missingModel": {"template": "three", "variant": "high"}
    },
    "agent": {"invalid": {"prompt": "agent", "model": "invalid", "variant": ""}}
  })");
  REQUIRE(plain(result).at("commands").is_object());
  CHECK(plain(result).at("commands").size() == 3);
  REQUIRE(plain(result).at("agents").is_object());
  CHECK(plain(result).at("agents").size() == 1);
  CHECK(pathsOf(result, cn::DiagnosticKind::unsupported) ==
        std::vector<std::string>{"command.invalidModel.model",
                                 "command.invalidVariant.variant",
                                 "command.missingModel.variant",
                                 "agent.invalid.model",
                                 "agent.invalid.variant"});
}

TEST_CASE("migrates the legacy thinking block-binding opt-out into model compatibility",
          "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "provider": {
      "gateway": {
        "models": {
          "anthropic": {
            "options": {"thinking": {"type": "adaptive", "blockBinding": false}, "effort": "high"}
          },
          "bedrock": {"options": {"reasoningConfig": {"blockBinding": false}}},
          "both": {
            "options": {
              "thinking": {"type": "adaptive", "blockBinding": false},
              "reasoningConfig": {"type": "adaptive", "blockBinding": false}
            }
          },
          "untouched": {"options": {"thinking": {"type": "adaptive"}}}
        }
      }
    }
  })");
  const Json providers = plain(result).at("providers");
  CHECK(atPath(providers, {"gateway", "models", "anthropic", "compatibility", "supportsThinkingBlockBinding"}) ==
        false);
  CHECK(atPath(providers, {"gateway", "models", "anthropic", "settings", "thinking"}) ==
        Json::parse(R"({"type": "adaptive"})"));
  CHECK(atPath(providers, {"gateway", "models", "anthropic", "settings", "effort"}) == "high");
  CHECK(atPath(providers, {"gateway", "models", "bedrock", "compatibility", "supportsThinkingBlockBinding"}) ==
        false);
  CHECK(atPath(providers, {"gateway", "models", "bedrock", "settings"}) == Json::object());
  CHECK(atPath(providers, {"gateway", "models", "both", "compatibility", "supportsThinkingBlockBinding"}) ==
        false);
  CHECK(atPath(providers, {"gateway", "models", "both", "settings", "thinking"}) ==
        Json::parse(R"({"type": "adaptive"})"));
  CHECK(atPath(providers, {"gateway", "models", "both", "settings", "reasoningConfig"}) ==
        Json::parse(R"({"type": "adaptive"})"));
  CHECK_FALSE(
      hasPath(providers, {"gateway", "models", "bedrock", "settings", "reasoningConfig"}));
  CHECK_FALSE(
      hasPath(providers, {"gateway", "models", "both", "settings", "thinking", "blockBinding"}));
  CHECK_FALSE(
      hasPath(providers, {"gateway", "models", "both", "settings", "reasoningConfig", "blockBinding"}));
  CHECK_FALSE(hasPath(providers, {"gateway", "models", "untouched", "compatibility"}));
}

TEST_CASE("migrates the legacy setCacheKey provider option into provider compatibility",
          "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "provider": {
      "proxy": {
        "npm": "@ai-sdk/openai-compatible",
        "options": {"baseURL": "https://proxy.test/v1", "setCacheKey": true}
      },
      "openai": {"options": {"setCacheKey": false}},
      "untouched": {"options": {"baseURL": "https://untouched.test/v1"}}
    }
  })");
  const Json providers = plain(result).at("providers");
  CHECK(atPath(providers, {"proxy", "compatibility", "supportsPromptCacheKey"}) == true);
  CHECK(atPath(providers, {"proxy", "settings", "baseURL"}) == "https://proxy.test/v1");
  CHECK(atPath(providers, {"openai", "compatibility", "supportsPromptCacheKey"}) == false);
  CHECK_FALSE(hasPath(providers, {"proxy", "settings", "setCacheKey"}));
  CHECK_FALSE(hasPath(providers, {"openai", "settings", "setCacheKey"}));
  CHECK_FALSE(hasPath(providers, {"untouched", "compatibility"}));
}

TEST_CASE("drops V1 Copilot enterpriseUrl and variant disabled flags, which aren't provider options",
          "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "provider": {
      "github-copilot": {
        "options": {"enterpriseUrl": "github.example.com"},
        "models": {
          "gpt-5": {
            "variants": {
              "high": {"disabled": true},
              "low": {"disabled": false, "reasoningEffort": "low"}
            }
          }
        }
      }
    }
  })");
  const Json providers = plain(result).at("providers");
  CHECK(atPath(providers, {"github-copilot", "settings"}) == Json::object());
  CHECK(atPath(providers, {"github-copilot", "models", "gpt-5", "variants"}) ==
        Json::parse(R"([
          {"id": "high", "settings": {}},
          {"id": "low", "settings": {"reasoningEffort": "low"}}
        ])"));
  CHECK_FALSE(hasPath(providers, {"github-copilot", "settings", "enterpriseUrl"}));
  CHECK(providers.dump().find("disabled") == std::string::npos);
}

TEST_CASE("invalid legacy provider overlays skip only that provider", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "provider": {
      "headers": {"options": {"headers": {"valid": "yes", "invalid": 1}}},
      "body": {"options": {"body": "not-an-object"}},
      "valid": {"options": {"headers": {"valid": "yes"}, "body": {"trace": true}}}
    }
  })");
  CHECK(plain(result).at("providers") == Json::parse(R"({
    "valid": {
      "settings": {},
      "headers": {"valid": "yes"},
      "body": {"trace": true}
    }
  })"));
  CHECK(pathsOf(result, cn::DiagnosticKind::invalid) ==
        std::vector<std::string>{"provider.headers.options.headers", "provider.body.options.body"});
}

TEST_CASE("preserves explicit false, zero, empty list, and empty map presence", "[config-normalize]") {
  const cn::Outcome result = normalizeText(R"({
    "snapshot": false,
    "autoshare": false,
    "references": {},
    "commands": {},
    "agents": {},
    "providers": {},
    "instructions": [],
    "experimental": {"subagent_depth": 0, "location_idle_timeout": false}
  })");
  const Json encoded = plain(result);
  CHECK(encoded.at("snapshots") == false);
  CHECK(encoded.at("references") == Json::object());
  CHECK(encoded.at("commands") == Json::object());
  CHECK(encoded.at("agents") == Json::object());
  CHECK(encoded.at("providers") == Json::object());
  CHECK(encoded.at("instructions") == Json::array());
  CHECK(encoded.at("experimental") ==
        Json::parse(R"({"subagent_depth": 0, "location_idle_timeout": false})"));
  CHECK_FALSE(encoded.contains("share"));
}
