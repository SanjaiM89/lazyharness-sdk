#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>
#include <vector>

#include "ai/claude_agent/catch_up.hpp"
#include "ai/claude_agent/convert_to_claude_message.hpp"
#include "ai/claude_agent/decide.hpp"
#include "ai/claude_agent/fingerprint.hpp"
#include "ai/claude_agent/prompt.hpp"
#include "ai/claude_agent/record.hpp"

using namespace lazycode::ai::claude_agent;
using lazycode::schema::Json;

namespace {

prompt::Prompt slice(const prompt::Prompt &value, std::size_t count) {
  return prompt::Prompt(value.begin(), value.begin() + static_cast<std::ptrdiff_t>(count));
}

std::vector<sync_record::Checkpoint> historyOf(const prompt::Prompt &value) {
  std::vector<sync_record::Checkpoint> history;
  for (const auto &group : fingerprint::groups(value)) history.push_back(sync_record::Checkpoint{group.hash, std::nullopt});
  return history;
}

std::vector<std::string> hashes(const prompt::Prompt &value) {
  std::vector<std::string> result;
  for (const auto &group : fingerprint::groups(value)) result.push_back(group.hash);
  return result;
}

Json textOutput(const std::string &value) { return Json{{"type", "text"}, {"value", value}}; }

}  // namespace

TEST_CASE("an interrupted reply continues after the submitted input without hiding earlier edits or missed turns",
          "[claude-agent-sync]") {
  using namespace prompt;
  const Prompt past = {user("First marker"), assistant("COPPER-OTTER")};
  Prompt input = past;
  input.push_back(user("List animals"));
  sync_record::Record saved;
  saved.claudeSessionID = "claude-a";
  saved.history = historyOf(input);
  saved.interrupted = true;

  Prompt withPartial = input;
  withPartial.push_back(assistant("1. Ot"));
  withPartial.push_back(user("Stop"));
  REQUIRE(sync_decision::decide(withPartial, &saved) == sync_decision::Decision{"continue", 4});

  // With no saved partial reply, the next user message must not merge into the submitted input.
  Prompt withoutPartial = input;
  withoutPartial.push_back(user("Stop"));
  REQUIRE(sync_decision::decide(withoutPartial, &saved) == sync_decision::Decision{"continue", 3});

  Prompt missedTurns = input;
  missedTurns.push_back(assistant("1. Ot"));
  missedTurns.push_back(user("Other model"));
  missedTurns.push_back(assistant("New answer"));
  missedTurns.push_back(user("Back"));
  REQUIRE(sync_decision::decide(missedTurns, &saved) == sync_decision::Decision{"catch-up", 4});

  Prompt edited = {past[0], assistant("Edited"), input[2], user("Stop")};
  REQUIRE(sync_decision::decide(edited, &saved).kind == "changed");
}

TEST_CASE("branches only at a matching checkpoint, never midway through a group of tool calls",
          "[claude-agent-sync]") {
  using namespace prompt;
  const Prompt past = {user("First marker"), assistant("COPPER-OTTER")};
  Prompt history = past;
  history.push_back(user("Read two files"));
  Message calls;
  calls.role = Role::Assistant;
  calls.content.push_back(toolCallPart("a", "read", Json{{"path", "a"}}));
  calls.content.push_back(toolCallPart("b", "read", Json{{"path", "b"}}));
  history.push_back(calls);
  history.push_back(tool({toolResultPart("a", "read", textOutput("A"))}));
  history.push_back(tool({toolResultPart("b", "read", textOutput("B"))}));
  history.push_back(assistant("Read both"));

  const auto grouped = fingerprint::groups(history);
  sync_record::Record saved;
  saved.claudeSessionID = "source";
  for (std::size_t index = 0; index < grouped.size(); index++) {
    saved.history.push_back(sync_record::Checkpoint{grouped[index].hash, "uuid-" + std::to_string(index)});
  }

  REQUIRE_FALSE(sync_decision::boundary(slice(history, 1), &saved).has_value());
  REQUIRE(sync_decision::boundary(slice(history, 3), &saved)->messageID == "uuid-1");
  REQUIRE(sync_decision::boundary(slice(history, 4), &saved)->messageID == "uuid-2");
  REQUIRE(sync_decision::boundary(slice(history, 5), &saved)->messageID == "uuid-2");
  REQUIRE(sync_decision::boundary(history, &saved)->messageID == "uuid-6");
  Prompt edited = history;
  edited[0] = user("Edited source");
  REQUIRE_FALSE(sync_decision::boundary(edited, &saved).has_value());

  sync_record::Record noBoundary = saved;
  for (auto &checkpoint : noBoundary.history) checkpoint.claudeMessageID.reset();
  REQUIRE_FALSE(sync_decision::boundary(history, &noBoundary).has_value());
}

TEST_CASE("chooses all four cases and never resumes a record without history", "[claude-agent-sync]") {
  using namespace prompt;
  const Prompt past = {user("First marker"), assistant("COPPER-OTTER")};
  sync_record::Record record;
  record.claudeSessionID = "claude-a";
  record.history = historyOf(past);

  Prompt next = past;
  next.push_back(user("Next"));
  REQUIRE(sync_decision::decide(next, &record) == sync_decision::Decision{"continue", 2});

  Prompt catchUp = past;
  catchUp.push_back(user("Other model"));
  catchUp.push_back(assistant("LILAC-HERON"));
  catchUp.push_back(user("Next"));
  REQUIRE(sync_decision::decide(catchUp, &record) == sync_decision::Decision{"catch-up", 2});

  Prompt edited = {past[0], assistant("Edited"), user("Next")};
  REQUIRE(sync_decision::decide(edited, &record) == sync_decision::Decision{"changed", 0});

  Prompt undo = {past[0], user("Undo")};
  REQUIRE(sync_decision::decide(undo, &record).kind == "fresh");
  Prompt partial = {past[0]};
  REQUIRE(sync_decision::decide(partial, &record).kind == "changed");
  Prompt compacted = {user("Compacted summary"), user("Next")};
  REQUIRE(sync_decision::decide(compacted, &record).kind == "fresh");
  sync_record::Record old;
  old.claudeSessionID = "old";
  REQUIRE(sync_decision::decide(next, &old).kind == "fresh");
}

TEST_CASE("ignores thinking, metadata and reordered user notes, but notices changed visible text",
          "[claude-agent-sync]") {
  using namespace prompt;
  const Prompt past = {user("First marker"), assistant("COPPER-OTTER")};
  Prompt original = {user("Plan reminder"), past[0], past[1]};
  Prompt changed = {past[0], user("Plan reminder")};
  Message reply;
  reply.role = Role::Assistant;
  reply.content.push_back(reasoningPart("Private reasoning"));
  reply.content.push_back(textPart("COPPER-"));
  reply.content.push_back(textPart("OTTER"));
  changed.push_back(reply);

  REQUIRE(hashes(changed) == hashes(original));
  Prompt changedReminder = {user("Changed reminder"), past[0], past[1]};
  REQUIRE(hashes(changedReminder) != hashes(original));
}

TEST_CASE("compares tool inputs independent of key order and keeps tool images with their result",
          "[claude-agent-sync]") {
  using namespace prompt;
  Prompt value;
  Message call;
  call.role = Role::Assistant;
  call.content.push_back(toolCallPart("call-a", "read", Json{{"path", "image.png"}, {"offset", 1}}));
  value.push_back(call);
  value.push_back(tool({toolResultPart("call-a", "read", textOutput("Image follows"))}));
  Message media;
  media.role = Role::User;
  media.content.push_back(textPart("Attached media from tool result:"));
  media.content.push_back(filePart("image/png", FileData::bytes({1, 2})));
  value.push_back(media);

  const auto grouped = fingerprint::groups(value);
  REQUIRE(grouped.size() == 2);
  REQUIRE(grouped[0].role == "assistant");
  REQUIRE(grouped[1].role == "tool");
  REQUIRE(grouped[1].end == 3);

  value[0] = Message{Role::Assistant, {toolCallPart("call-a", "read", Json{{"offset", 1}, {"path", "image.png"}})}};
  Message mediaBase64;
  mediaBase64.role = Role::User;
  mediaBase64.content.push_back(textPart("Attached media from tool result:"));
  mediaBase64.content.push_back(filePart("image/png", FileData::base64("AQI=")));
  value[2] = mediaBase64;
  REQUIRE(fingerprint::groups(value) == grouped);

  value[1] = tool({toolResultPart("call-a", "read", textOutput("Edited output"))});
  REQUIRE(fingerprint::groups(value)[1].hash != grouped[1].hash);
}

TEST_CASE("catch-up includes only missed turns and leaves the current request outside the checkpoint",
          "[claude-agent-sync]") {
  using namespace prompt;
  Prompt value = {user("First marker"), assistant("COPPER-OTTER"), user("Other model"), assistant("LILAC-HERON"),
                  user("What happened?")};
  const auto blocks = catch_up::content(value, 2);
  const std::string text = Json(blocks).dump();
  REQUIRE(text.find("COPPER-OTTER") == std::string::npos);
  REQUIRE(text.find("LILAC-HERON") != std::string::npos);
  REQUIRE(blocks[blocks.size() - 2] == Json{{"type", "text"}, {"text", "</conversation-checkpoint>"}});
  REQUIRE(blocks.back() == Json{{"type", "text"}, {"text", "What happened?"}});
  REQUIRE(catch_up::content(value, 4) ==
          std::vector<Json>{Json{{"type", "text"}, {"text", "What happened?"}}});
}

TEST_CASE("catch-up preserves tool calls, results, images and PDFs, excluding reasoning", "[claude-agent-sync]") {
  using namespace prompt;
  Prompt value;
  value.push_back(user("Read the files"));
  Message call;
  call.role = Role::Assistant;
  call.content.push_back(reasoningPart("PRIVATE"));
  call.content.push_back(toolCallPart("a", "read", Json{{"path", "marker.txt"}}));
  value.push_back(call);
  value.push_back(tool({toolResultPart("a", "read", textOutput("LEMON-IBIS\nSecond line"))}));
  Message media;
  media.role = Role::User;
  media.content.push_back(textPart("Attached media from tool result:"));
  media.content.push_back(filePart("image/png", FileData::base64("AQI="), "swatch.png"));
  media.content.push_back(filePart("application/pdf", FileData::base64("AwQ=")));
  media.content.push_back(filePart("image/bmp", FileData::base64("Qk0=")));
  value.push_back(media);
  Message current;
  current.role = Role::User;
  current.content.push_back(textPart("Continue"));
  current.content.push_back(filePart("image/png", FileData::base64("BQY=")));
  value.push_back(current);

  const auto blocks = catch_up::content(value);
  const std::string text = Json(blocks).dump();
  REQUIRE(text.find("marker.txt") != std::string::npos);
  REQUIRE(text.find("LEMON-IBIS") != std::string::npos);
  REQUIRE(text.find("PRIVATE") == std::string::npos);

  const std::vector<Json> expected = {
      Json{{"type", "text"}, {"text", "<tool>"}},
      Json{{"type", "text"}, {"text", "Attached media from tool result:"}},
      Json{{"type", "document"},
           {"source",
            Json{{"type", "content"},
                 {"content", Json::array({Json{{"type", "image"},
                                                {"source", Json{{"type", "base64"},
                                                                {"media_type", "image/png"},
                                                                {"data", "AQI="}}}}})}}},
           {"title", "swatch.png"}},
      Json{{"type", "document"},
           {"source", Json{{"type", "base64"}, {"media_type", "application/pdf"}, {"data", "AwQ="}}}},
      Json{{"type", "text"}, {"text", "[image/bmp was left out: Claude Code cannot read this file type.]"}},
      Json{{"type", "text"}, {"text", "</tool>"}},
      Json{{"type", "text"}, {"text", "</conversation-checkpoint>"}},
      Json{{"type", "text"}, {"text", "Continue"}},
      Json{{"type", "image"},
           {"source", Json{{"type", "base64"}, {"media_type", "image/png"}, {"data", "BQY="}}}},
  };
  REQUIRE(blocks.size() >= expected.size());
  const std::vector<Json> tail(blocks.end() - static_cast<std::ptrdiff_t>(expected.size()), blocks.end());
  REQUIRE(tail == expected);
}
