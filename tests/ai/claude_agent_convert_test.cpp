#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/convert_to_claude_message.hpp"
#include "ai/claude_agent/prompt.hpp"
#include "ai/claude_agent/stream.hpp"
#include "ai/claude_agent/system_prompt.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::claude_agent;
using lazycode::schema::Json;
namespace ai_schema = lazycode::ai::schema;

namespace {

std::vector<Json> loadClaudeMessages(const std::string &name) {
  std::ifstream input(std::string(TEST_DATA_DIR) + "/claude_agent/recordings/" + name + ".jsonl");
  REQUIRE(input.good());
  std::string line;
  REQUIRE(std::getline(input, line));  // header
  std::vector<Json> messages;
  while (std::getline(input, line)) {
    if (line.empty()) continue;
    const Json entry = Json::parse(line);
    if (entry.value("from", "") != "claude") continue;
    if (!entry.contains("message")) continue;
    messages.push_back(entry.at("message"));
  }
  return messages;
}

Json recordedResult(const std::string &name, size_t index = 0) {
  size_t found = 0;
  for (const auto &message : loadClaudeMessages(name)) {
    if (message.value("type", "") != "result") continue;
    if (found == index) return message;
    ++found;
  }
  FAIL("No result " << index << " in " << name);
  return Json();
}

std::vector<stream::Part> firstToolReply(const std::vector<std::string> &tools) {
  auto convert = stream::make(tools);
  std::vector<stream::Part> parts;
  for (const auto &message : loadClaudeMessages("tools")) {
    if (message.value("type", "") == "control_response") continue;
    for (auto &part : convert(message)) parts.push_back(std::move(part));
    if (message.value("type", "") == "stream_event" && message.contains("event") &&
        message.at("event").value("type", "") == "message_stop") {
      break;
    }
  }
  return parts;
}

const Json &firstRateLimitInfo() {
  static const Json info = [] {
    for (const auto &message : loadClaudeMessages("tools")) {
      if (message.value("type", "") == "rate_limit_event") return message.at("rate_limit_info");
    }
    FAIL("Expected a recorded rate limit event");
    return Json();
  }();
  return info;
}

const std::vector<std::string> offeredTools{"lookup", "confirm"};

}  // namespace

TEST_CASE("calls to tools we did not offer are left to Claude Code and do not end the step", "[claude-agent-convert]") {
  const auto offered = firstToolReply(offeredTools);
  size_t toolCalls = 0;
  for (const auto &part : offered) {
    if (stream::type(part) == "tool-call") ++toolCalls;
  }
  REQUIRE(toolCalls == 2);
  REQUIRE_FALSE(offered.empty());
  REQUIRE(stream::type(offered.back()) == "finish");
  const auto &finish = std::get<stream::Finish>(offered.back());
  REQUIRE(finish.finishReason.reason == ai_schema::FinishReason::tool_calls);

  const auto unknown = firstToolReply({"confirm"});
  for (const auto &part : unknown) {
    REQUIRE(stream::type(part) != "tool-call");
    REQUIRE(stream::type(part) != "finish");
  }
}

TEST_CASE("a step's finish carries the plan usage Claude Code reported during it", "[claude-agent-convert]") {
  const auto offered = firstToolReply(offeredTools);
  REQUIRE_FALSE(offered.empty());
  REQUIRE(stream::type(offered.back()) == "finish");
  const auto &finish = std::get<stream::Finish>(offered.back());
  REQUIRE(finish.providerMetadata.has_value());
  REQUIRE(*finish.providerMetadata == Json{{"claude-agent", Json{{"rateLimit", firstRateLimitInfo()}}}});

  const auto result = stream::make({})(recordedResult("text"));
  REQUIRE_FALSE(result.empty());
  REQUIRE(stream::type(result.back()) == "finish");
  REQUIRE_FALSE(std::get<stream::Finish>(result.back()).providerMetadata.has_value());
}

TEST_CASE("utility calls keep system instructions separate from conversation content and omit thinking",
          "[claude-agent-convert]") {
  prompt::Prompt value;
  value.push_back(prompt::system("Summarize this conversation."));
  value.push_back(prompt::system("Use one sentence."));
  value.push_back(prompt::user("First question"));
  value.push_back(prompt::Message{prompt::Role::Assistant,
                                  {prompt::reasoningPart("Private reasoning"), prompt::textPart("First answer")}});
  value.push_back(prompt::user("Follow-up"));

  REQUIRE(system_prompt::utility(value) == "Summarize this conversation.\n\nUse one sentence.");
  const std::vector<Json> expected{
      Json{{"type", "text"}, {"text", "<user>"}},
      Json{{"type", "text"}, {"text", "First question"}},
      Json{{"type", "text"}, {"text", "</user>"}},
      Json{{"type", "text"}, {"text", "<assistant>"}},
      Json{{"type", "text"}, {"text", "First answer"}},
      Json{{"type", "text"}, {"text", "</assistant>"}},
      Json{{"type", "text"}, {"text", "<user>"}},
      Json{{"type", "text"}, {"text", "Follow-up"}},
      Json{{"type", "text"}, {"text", "</user>"}},
  };
  REQUIRE(convert_to_claude_message::content(value) == expected);
}

TEST_CASE("preserves byte/base64/URL image and PDF attachments", "[claude-agent-convert]") {
  prompt::Prompt value{
      prompt::Message{prompt::Role::User,
                      {prompt::textPart("/compact @README.md are literal text"),
                       prompt::filePart("image/png", prompt::FileData::bytes({1, 2, 3}), "chart.png"),
                       prompt::filePart("application/pdf", prompt::FileData::base64("cGRm"), "report.pdf"),
                       prompt::filePart("image/jpeg",
                                        prompt::FileData::url("https://example.com/photo.jpg"))}}};
  const std::vector<Json> expected{
      Json{{"type", "text"}, {"text", "/compact @README.md are literal text"}},
      Json{{"type", "text"}, {"text", "Attached image: chart.png"}},
      Json{{"type", "image"},
           {"source", Json{{"type", "base64"}, {"media_type", "image/png"}, {"data", "AQID"}}}},
      Json{{"type", "document"},
           {"source", Json{{"type", "base64"}, {"media_type", "application/pdf"}, {"data", "cGRm"}}},
           {"title", "report.pdf"}},
      Json{{"type", "image"},
           {"source", Json{{"type", "url"}, {"url", "https://example.com/photo.jpg"}}}},
  };
  REQUIRE(convert_to_claude_message::content(value) == expected);
}
