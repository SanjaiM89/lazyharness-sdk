#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "ai/utils/sanitize.hpp"
#include "schema/codec.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;
using Json = lazycode::schema::Json;

constexpr char kLoneHigh[] = "\xED\xA0\x80";  // WTF-8 for U+D800
constexpr char kLoneLow[] = "\xED\xB0\x80";   // WTF-8 for U+DC00
constexpr char kReplacement[] = "\xEF\xBF\xBD";
constexpr char kEmoji[] = "\xF0\x9F\x98\x80";

model::Model testModel() {
  api::LanguageApi value = lazycode::ai::protocols::openai_chat::api();
  value.host.baseURL = api::BaseURL(std::string("https://api.openai.test/v1/"));
  value.auth = lazycode::ai::route::auth::bearer("test");
  value.host.metadataKey = "openai";
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "gpt-4o-mini";
  out.provider = "openai";
  out.language = model::LanguageFields{.api = value};
  return out;
}

Json toolDefinition() {
  return Json{{"type", "tool"},
              {"name", "lookup"},
              {"description", "Look something up"},
              {"inputSchema", {{"type", "object"}, {"properties", {{"query", {{"type", "string"}}}}}}}};
}

}  // namespace

TEST_CASE("replaces lone surrogates in nested message text, tool input, and tool output", "[sanitize]") {
  const Json dirty = Json{
      {"system", std::string("system ") + kLoneHigh},
      {"tools", Json::array({toolDefinition()})},
      {"messages",
       Json::array({
           Json{{"role", "user"}, {"content", std::string("user ") + kLoneLow + " " + kEmoji}},
           Json{{"role", "assistant"},
                {"content",
                 {{{"type", "tool-call"},
                   {"id", "call_1"},
                   {"name", "lookup"},
                   {"input", {{"q" + std::string(kLoneHigh), std::string("input ") + kLoneLow}}}}}}},
           Json{{"role", "tool"},
                {"content",
                 {{{"type", "tool-result"},
                   {"id", "call_1"},
                   {"name", "lookup"},
                   {"result", {{"output", Json::array({std::string("result ") + kLoneHigh, "valid"})}}}}}}},
       })},
  };

  const Json sanitizedTree = lazycode::ai::utils::sanitizeSurrogates(dirty);
  text::RequestInput input;
  input.model = testModel();
  input.system = sanitizedTree.at("system");
  for (const auto &tool : sanitizedTree.at("tools")) input.tools.push_back(tool);
  for (const auto &message : sanitizedTree.at("messages")) input.messages.push_back(message);
  const auto sanitized = text::request(input);

  for (const auto &message : sanitized.messages) {
    REQUIRE(lazycode::schema::decode<schema::Message>(lazycode::schema::encode(message)).hasValue());
  }
  REQUIRE(sanitized.system == std::vector<schema::SystemPart>{
                                 schema::SystemPart{.text = std::string("system ") + kReplacement}});
  REQUIRE(sanitized.messages.size() == 3);
  const auto &user = std::get<schema::UserMessage>(sanitized.messages[0]);
  REQUIRE(user.content == std::vector<std::variant<schema::TextPart, schema::MediaPart>>{
                               schema::TextPart{.text = std::string("user ") + kReplacement + " " + kEmoji}});
  const auto &assistant = std::get<schema::AssistantMessage>(sanitized.messages[1]);
  const auto &call = std::get<schema::ToolCallPart>(assistant.content[0]);
  REQUIRE(call.input == Json{{"q" + std::string(kReplacement), std::string("input ") + kReplacement}});
  const auto &tool = std::get<schema::ToolMessage>(sanitized.messages[2]);
  const auto &result = std::get<schema::ToolResultJson>(tool.content[0].result);
  REQUIRE(result.value == Json{{"output", Json::array({std::string("result ") + kReplacement, "valid"})}});
}

TEST_CASE("keeps clean requests equal and shares unchanged nested values", "[sanitize]") {
  const Json cleanInput = Json{
      {"system", "system"},
      {"tools", Json::array({toolDefinition()})},
      {"messages",
       Json::array({
           Json{{"role", "user"}, {"content", std::string("hello ") + kEmoji}},
           Json{{"role", "assistant"}, {"content", "hi"}},
           Json{{"role", "user"}, {"content", std::string("bad ") + kLoneHigh}},
       })},
  };
  auto makeInput = [&](const Json &tree) {
    text::RequestInput input;
    input.model = testModel();
    input.system = tree.at("system");
    for (const auto &tool : tree.at("tools")) input.tools.push_back(tool);
    for (const auto &message : tree.at("messages")) input.messages.push_back(message);
    return input;
  };

  const auto request = text::request(makeInput(cleanInput));
  const Json sanitizedTree = lazycode::ai::utils::sanitizeSurrogates(cleanInput);
  const auto sanitized = text::request(makeInput(sanitizedTree));

  REQUIRE(sanitized.messages[0] == request.messages[0]);
  REQUIRE(sanitized.messages[1] == request.messages[1]);
  REQUIRE(sanitized.messages[2] != request.messages[2]);
  REQUIRE(sanitized.messages[2] == schema::user(std::string("bad ") + kReplacement));
  REQUIRE(sanitized.tools.size() == 1);
  REQUIRE(lazycode::schema::encode(sanitized.tools[0]) == lazycode::schema::encode(request.tools[0]));

  const Json clean = Json{{"system", "system"},
                          {"tools", Json::array({toolDefinition()})},
                          {"messages", Json::array({Json{{"role", "user"}, {"content", std::string("hello ") + kEmoji}},
                                                    Json{{"role", "assistant"}, {"content", "hi"}}})}};
  REQUIRE(lazycode::ai::utils::sanitizeSurrogates(clean) == clean);
  const auto cleanRequest = text::request(makeInput(clean));
  REQUIRE(lazycode::ai::utils::sanitizeSurrogates(clean) == clean);
  REQUIRE(cleanRequest.messages.size() == 2);
}
