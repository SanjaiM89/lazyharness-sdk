#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/protocols/anthropic_messages.hpp"
#include "ai/route/client.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace anthropic = lazycode::ai::protocols::anthropic_messages;
namespace client = lazycode::ai::route::client;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

model::Model languageModel(std::string id, std::string provider = "anthropic") {
  api::LanguageApi bound = anthropic::api();
  bound.host.baseURL = api::BaseURL(std::string("https://api.anthropic.com/v1"));
  bound.host.metadataKey = "anthropic";
  model::Model out;
  out.kind = api::Kind::language;
  out.id = std::move(id);
  out.provider = std::move(provider);
  out.language = model::LanguageFields{.api = std::move(bound)};
  return out;
}

struct CompiledCall {
  Json body;
  std::map<std::string, std::string> headers;
};

CompiledCall compileCall(const text::RequestInput &input) {
  const auto request = text::request(input);
  auto compiled = runAwaitable(client::compile(request));
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  REQUIRE(compiled.value().prepared.has_value());
  return CompiledCall{*compiled.value().body, compiled.value().prepared->request.headers};
}

}  // namespace

TEST_CASE("preserves explicit thinking settings and combines required beta headers",
          "[anthropic-thinking-binding]") {
  const std::vector<Json> thinkings = {
      Json{{"type", "disabled"}},
      Json{{"type", "between_tools"}},
      Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "error"}}}},
  };
  for (const auto &thinking : thinkings) {
    text::RequestInput input;
    input.model = languageModel("claude-fable-5-1");
    input.prompt = Json("Hello");
    input.native = Json{{"thinking", thinking},
                        {"contextManagement", {{"edits", Json::array({Json{{"type", "compact_20260112"}}})}}}};
    const auto compiled = compileCall(input);
    REQUIRE(compiled.body["thinking"] == thinking);
    const std::string type = thinking["type"];
    REQUIRE(compiled.headers.at("anthropic-beta") ==
            (type == "disabled" || type == "between_tools"
                 ? std::string("interleaved-thinking-2025-05-14,compact-2026-01-12")
                 : std::string("interleaved-thinking-2025-05-14,compact-2026-01-12,thinking-binding-controls-2026-08-01")));
  }
}

TEST_CASE("adds the thinking-titles beta header only when display is titles",
          "[anthropic-thinking-binding]") {
  const std::vector<std::tuple<std::string, std::string, std::string>> cases = {
      {"claude-opus-5-6", "titles",
       "interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01,thinking-display-titles-2026-12-01"},
      {"claude-opus-5-6", "summarized",
       "interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01"},
      {"claude-opus-5-6", "omitted",
       "interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01"},
      {"claude-opus-4-8", "titles",
       "interleaved-thinking-2025-05-14,thinking-display-titles-2026-12-01"},
      {"claude-opus-4-8", "summarized", "interleaved-thinking-2025-05-14"},
  };
  for (const auto &[id, display, expected] : cases) {
    text::RequestInput input;
    input.model = languageModel(id);
    input.prompt = Json("Hello");
    input.native = Json{{"thinking", {{"type", "adaptive"}, {"display", display}}}};
    const auto compiled = compileCall(input);
    REQUIRE(compiled.headers.at("anthropic-beta") == expected);
  }
}

TEST_CASE("thinking-binding defaults for claude-fable-5-1", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-fable-5-1");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-mythos-5-1", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-mythos-5-1");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-fable-5.1", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-fable-5.1");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for anthropic/claude-fable-5.1", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("anthropic/claude-fable-5.1");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-fable-5-1@default", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-fable-5-1@default");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-fable-5-1@20260901", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-fable-5-1@20260901");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-opus-5-6", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-opus-5-6");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-sonnet-5-6", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-sonnet-5-6");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-opus-5-6@default", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-opus-5-6@default");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for anthropic/claude-opus-5.6", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("anthropic/claude-opus-5.6");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-sonnet-6", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-sonnet-6");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE(compiled.body["thinking"] ==
          Json{{"type", "adaptive"}, {"block_binding", {{"prefix_mismatch_behavior", "drop_block"}}}});
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,thinking-binding-controls-2026-08-01");
}

TEST_CASE("thinking-binding defaults for claude-opus-5-20260901", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-opus-5-20260901");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE_FALSE(compiled.body.contains("thinking"));
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14");
}

TEST_CASE("thinking-binding defaults for claude-opus-4-8", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-opus-4-8");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE_FALSE(compiled.body.contains("thinking"));
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14");
}

TEST_CASE("thinking-binding defaults for anthropic/claude-opus-4.8", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("anthropic/claude-opus-4.8");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE_FALSE(compiled.body.contains("thinking"));
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14");
}

TEST_CASE("thinking-binding defaults for claude-fable-5@default", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("claude-fable-5@default");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE_FALSE(compiled.body.contains("thinking"));
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14");
}

TEST_CASE("thinking-binding defaults for kimi-k2.5", "[anthropic-thinking-binding]") {
  text::RequestInput input;
  input.model = languageModel("kimi-k2.5");
  input.prompt = Json("Hello");
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  const auto compiled = compileCall(input);
  REQUIRE_FALSE(compiled.body.contains("thinking"));
  REQUIRE(compiled.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14");
}
