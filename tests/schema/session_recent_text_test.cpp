#include <catch2/catch_test_macros.hpp>

#include "schema/session_recent_text.hpp"
#include "schema/session_stored.hpp"

using namespace lazycode::schema;
namespace stored = lazycode::schema::session_stored;
namespace recent = lazycode::schema::session_recent_text;
namespace sm = lazycode::schema::session_message;

namespace {

const std::string HASH_A(64, 'a');
const std::string HASH_B(64, 'b');

Json userInfoJson() {
  return Json{{"type", "user"},
              {"id", "msg_user"},
              {"time", {{"created", 1}}},
              {"text", "hello"},
              {"skills",
               Json::array({Json{{"id", "skill_a"}, {"name", "alpha"}, {"text", "Alpha body"}},
                            Json{{"id", "skill_b"}, {"name", "beta"}}})},
              {"files",
               Json::array({Json{{"data", "aGVsbG8="},
                                 {"mime", "text/plain"},
                                 {"source", {{"type", "inline"}}},
                                 {"name", "hello.txt"}},
                            Json{{"data", "aGVsbG8="},
                                 {"mime", "image/png"},
                                 {"source", {{"type", "uri"}, {"uri", "file:///tmp/a.png"}}}}})}};
}

Json storedUserJson() {
  return Json{{"type", "user"},
              {"id", "msg_stored"},
              {"metadata", {{"source", "test"}}},
              {"time", {{"created", 5}}},
              {"text", "attached"},
              {"skills", Json::array({Json{{"id", "skill_a"}, {"name", "alpha"}, {"text", "Alpha body"}}})},
              {"files",
               Json::array({Json{{"uri", stored::ref(HASH_A)},
                                 {"mime", "application/pdf"},
                                 {"source", {{"type", "inline"}}},
                                 {"name", "spec.pdf"}},
                            Json{{"data", "aGVsbG8="},
                                 {"mime", "image/png"},
                                 {"source", {{"type", "uri"}, {"uri", "file:///tmp/b.png"}}}}})}};
}

}  // namespace

TEST_CASE("session stored ref helpers name blob hashes", "[session-stored]") {
  REQUIRE(stored::isValidRef(stored::ref(HASH_A)));
  REQUIRE_FALSE(stored::isValidRef("media:oops"));
  REQUIRE_FALSE(stored::isValidRef("media:" + std::string(64, 'A')));
  REQUIRE(stored::ref(HASH_A) == "media:" + HASH_A);
  REQUIRE(stored::refHash(stored::ref(HASH_A)) == HASH_A);
  REQUIRE(stored::refHash("media:short") == "short");
  REQUIRE(stored::refHash("short") == "");
}

TEST_CASE("session stored file ref and file union round-trip", "[session-stored]") {
  const Json refJson = {{"mime", "application/pdf"},
                        {"source", {{"type", "inline"}}},
                        {"name", "spec.pdf"},
                        {"description", "spec"},
                        {"mention", {{"start", 0}, {"end", 4}, {"text", "@spec"}}},
                        {"uri", stored::ref(HASH_A)}};
  const auto decodedRef = decode<stored::FileRef>(refJson);
  REQUIRE(decodedRef.hasValue());
  REQUIRE(encode(decodedRef.value()) == refJson);

  const auto fileRef = decode<stored::File>(refJson);
  REQUIRE(fileRef.hasValue());
  REQUIRE(std::holds_alternative<stored::FileRef>(fileRef.value()));
  REQUIRE(encode(fileRef.value()) == refJson);

  const Json attachmentJson = {{"data", "aGVsbG8="},
                               {"mime", "text/plain"},
                               {"source", {{"type", "uri"}, {"uri", "file:///tmp/a.txt"}}},
                               {"name", "a.txt"}};
  const auto attachment = decode<stored::File>(attachmentJson);
  REQUIRE(attachment.hasValue());
  REQUIRE(std::holds_alternative<prompt::FileAttachment>(attachment.value()));
  REQUIRE(encode(attachment.value()) == attachmentJson);

  Json bad = refJson;
  bad["uri"] = "media:oops";
  REQUIRE_FALSE(decode<stored::FileRef>(bad).hasValue());
  REQUIRE_FALSE(decode<stored::File>(bad).hasValue());
}

TEST_CASE("session stored tool file ref includes the file tag", "[session-stored]") {
  const Json value = {{"type", "file"},
                      {"uri", stored::ref(HASH_B)},
                      {"mime", "image/png"},
                      {"name", "shot.png"}};
  const auto decoded = decode<stored::ToolFileRef>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  const Json minimal = {{"type", "file"}, {"uri", stored::ref(HASH_B)}, {"mime", "image/png"}};
  const auto minimalDecoded = decode<stored::ToolFileRef>(minimal);
  REQUIRE(minimalDecoded.hasValue());
  REQUIRE(encode(minimalDecoded.value()) == minimal);

  Json bad = value;
  bad["type"] = "text";
  REQUIRE_FALSE(decode<stored::ToolFileRef>(bad).hasValue());
  bad = value;
  bad["uri"] = "blob_not_a_media_ref";
  REQUIRE_FALSE(decode<stored::ToolFileRef>(bad).hasValue());
}

TEST_CASE("session stored user payload and message round-trip file refs", "[session-stored]") {
  const Json payloadJson = {{"text", "queued"},
                            {"files",
                             Json::array({Json{{"uri", stored::ref(HASH_A)},
                                               {"mime", "image/png"},
                                               {"source", {{"type", "inline"}}},
                                               {"name", "shot.png"}}})},
                            {"agents", Json::array({Json{{"name", "explore"}}})},
                            {"skills", Json::array({Json{{"id", "skill_a"}, {"name", "alpha"}}})},
                            {"metadata", {{"tag", 1}}}};
  const auto payload = decode<stored::UserPayload>(payloadJson);
  REQUIRE(payload.hasValue());
  REQUIRE(encode(payload.value()) == payloadJson);

  const Json userJson = storedUserJson();
  const auto user = decode<stored::User>(userJson);
  REQUIRE(user.hasValue());
  REQUIRE(encode(user.value()) == userJson);
  REQUIRE(user.value().base.id == "msg_stored");
  REQUIRE(user.value().files.has_value());
  REQUIRE(std::holds_alternative<stored::FileRef>((*user.value().files)[0]));

  const Json minimal = {{"type", "user"}, {"id", "msg_min"}, {"time", {{"created", 0}}}, {"text", "hi"}};
  const auto minimalUser = decode<stored::User>(minimal);
  REQUIRE(minimalUser.hasValue());
  REQUIRE(encode(minimalUser.value()) == minimal);

  Json bad = minimal;
  bad["id"] = "evt_wrong";
  REQUIRE_FALSE(decode<stored::User>(bad).hasValue());
  bad = minimal;
  bad["type"] = "assistant";
  REQUIRE_FALSE(decode<stored::User>(bad).hasValue());
  bad = minimal;
  bad.erase("time");
  REQUIRE_FALSE(decode<stored::User>(bad).hasValue());
}

TEST_CASE("session recent text kept reads only string recent metadata", "[session-recent-text]") {
  sm::CompactionCompleted message;
  message.base.id = "msg_c";
  REQUIRE(recent::kept(message) == "");
  message.base.metadata = sm::Metadata{{"recent", ""}};
  REQUIRE(recent::kept(message) == "");
  message.base.metadata = sm::Metadata{{"recent", "previous text"}};
  REQUIRE(recent::kept(message) == "previous text");
  message.base.metadata = sm::Metadata{{"recent", 42}};
  REQUIRE(recent::kept(message) == "");
  message.base.metadata = sm::Metadata{{"recent", nullptr}};
  REQUIRE(recent::kept(message) == "");
}

TEST_CASE("session recent text truncates tool output by code point", "[session-recent-text]") {
  const std::string exact(1250, 'a');
  REQUIRE(recent::truncateToolOutput(exact) == exact);
  const std::string over(1251, 'a');
  REQUIRE(recent::truncateToolOutput(over) == std::string(1250, 'a') + "\n[truncated]");

  const std::string emoji = "\xf0\x9f\x98\x80";  // one code point, two UTF-16 units
  const std::string withAstral = std::string(1249, 'a') + emoji;
  REQUIRE(withAstral.size() > 1250);
  REQUIRE(recent::truncateToolOutput(withAstral) == withAstral);

  const std::string boundary = std::string(1250, 'b') + emoji;
  REQUIRE(recent::truncateToolOutput(boundary) == std::string(1250, 'b') + "\n[truncated]");

  const std::string trimmed = std::string(1248, 'c') + emoji + "tail";
  REQUIRE(recent::truncateToolOutput(trimmed) == std::string(1248, 'c') + emoji + "t\n[truncated]");

  const std::string many = std::string(1252, 'x');
  REQUIRE(recent::truncateToolOutput(many) == std::string(1250, 'x') + "\n[truncated]");
  REQUIRE(recent::truncateToolOutput("") == "");
}

TEST_CASE("session recent text serializes tool content", "[session-recent-text]") {
  const std::vector<tool::Content> content = {
      tool::TextContent{"first"},
      tool::FileContent{"media:" + HASH_A, "image/png", "shot.png"},
      tool::TextContent{"second"},
      tool::FileContent{"https://example.com/a.pdf", "application/pdf", std::nullopt},
  };
  REQUIRE(recent::serializeToolContent(content) ==
          "first\n[Attached image/png: shot.png]\nsecond\n[Attached application/pdf]");
  REQUIRE(recent::serializeToolContent({}).empty());
}

TEST_CASE("session recent text renders user, stored user and skill messages", "[session-recent-text]") {
  const auto user = decode<sm::Info>(userInfoJson());
  REQUIRE(user.hasValue());
  REQUIRE(recent::messageToText(user.value()) ==
          "[Skill activated: alpha]\nAlpha body\n"
          "[User]: hello\n"
          "[Attached text/plain: hello.txt]\n"
          "[Attached image/png: file:///tmp/a.png]");

  const auto storedUser = decode<stored::User>(storedUserJson());
  REQUIRE(storedUser.hasValue());
  REQUIRE(recent::messageToText(storedUser.value()) ==
          "[Skill activated: alpha]\nAlpha body\n"
          "[User]: attached\n"
          "[Attached application/pdf: spec.pdf]\n"
          "[Attached image/png: file:///tmp/b.png]");

  const Json plainUser = {{"type", "user"}, {"id", "msg_u"}, {"time", {{"created", 1}}}, {"text", "hi"}};
  const auto plain = decode<sm::Info>(plainUser);
  REQUIRE(plain.hasValue());
  REQUIRE(recent::messageToText(plain.value()) == "[User]: hi");

  const Json skill = {{"type", "skill"},
                      {"id", "msg_s"},
                      {"time", {{"created", 1}}},
                      {"skill", "skill_a"},
                      {"name", "alpha"},
                      {"text", "Body"}};
  const auto skillMessage = decode<sm::Info>(skill);
  REQUIRE(skillMessage.hasValue());
  REQUIRE(recent::messageToText(skillMessage.value()) == "[Skill activated: alpha]\nBody");
}

TEST_CASE("session recent text renders location, synthetic and shell messages", "[session-recent-text]") {
  const Json location = {{"type", "location-switched"},
                         {"id", "msg_l"},
                         {"time", {{"created", 1}}},
                         {"location", {{"directory", "/project"}}}};
  const auto locationMessage = decode<sm::Info>(location);
  REQUIRE(locationMessage.hasValue());
  REQUIRE(recent::messageToText(locationMessage.value()) ==
          "[User]: The working directory has been changed to /project.");

  const Json synthetic = {{"type", "synthetic"}, {"id", "msg_syn"}, {"time", {{"created", 1}}}, {"text", "ctx"}};
  const auto syntheticMessage = decode<sm::Info>(synthetic);
  REQUIRE(syntheticMessage.hasValue());
  REQUIRE(recent::messageToText(syntheticMessage.value()) == "[Synthetic context]: ctx");

  const Json shell = {{"type", "shell"},
                      {"id", "msg_sh"},
                      {"time", {{"created", 1}, {"completed", 2}}},
                      {"shellID", "sh_1"},
                      {"command", "echo hi"},
                      {"status", "exited"},
                      {"exit", 0},
                      {"output", {{"output", "hi\n"}, {"cursor", 3}, {"size", 3}, {"truncated", false}}}};
  const auto shellMessage = decode<sm::Info>(shell);
  REQUIRE(shellMessage.hasValue());
  REQUIRE(recent::messageToText(shellMessage.value()) == "[Shell]: echo hi\nhi\n");

  Json noOutput = shell;
  noOutput.erase("output");
  const auto shellNoOutput = decode<sm::Info>(noOutput);
  REQUIRE(shellNoOutput.hasValue());
  REQUIRE(recent::messageToText(shellNoOutput.value()) == "[Shell]: echo hi\n");

  Json background = shell;
  background["metadata"] = {{"background", true}};
  const auto shellBackground = decode<sm::Info>(background);
  REQUIRE(shellBackground.hasValue());
  REQUIRE(recent::messageToText(shellBackground.value()).empty());

  Json notBackground = shell;
  notBackground["metadata"] = {{"background", "true"}};
  const auto shellNotBackground = decode<sm::Info>(notBackground);
  REQUIRE(shellNotBackground.hasValue());
  REQUIRE(recent::messageToText(shellNotBackground.value()) == "[Shell]: echo hi\nhi\n");
}

TEST_CASE("session recent text renders assistant content and tool states", "[session-recent-text]") {
  const Json assistant = {
      {"type", "assistant"},
      {"id", "msg_a"},
      {"time", {{"created", 1}, {"completed", 5}}},
      {"agent", "build"},
      {"model", {{"id", "m"}, {"providerID", "p"}}},
      {"content",
       Json::array(
           {Json{{"type", "text"}, {"text", "Thinking"}},
            Json{{"type", "reasoning"}, {"text", "secret"}},
            Json{{"type", "tool"},
                 {"id", "call_stream"},
                 {"name", "grep"},
                 {"state", {{"status", "streaming"}, {"input", "{\"pattern\":\"x\""}}},
                 {"time", {{"created", 2}}}},
            Json{{"type", "tool"},
                 {"id", "call_run"},
                 {"name", "read"},
                 {"state",
                  {{"status", "running"},
                   {"input", {{"path", "a.txt"}, {"limit", 2}}},
                   {"metadata", Json::object()}}},
                 {"time", {{"created", 3}}}},
            Json{{"type", "tool"},
                 {"id", "call_done"},
                 {"name", "read"},
                 {"state",
                  {{"status", "completed"},
                   {"input", {{"path", "b.txt"}}},
                   {"content",
                    Json::array({Json{{"type", "text"}, {"text", "ok"}},
                                 Json{{"type", "file"},
                                      {"uri", "media:" + HASH_A},
                                      {"mime", "image/png"},
                                      {"name", "shot.png"}}})}}},
                 {"time", {{"created", 4}, {"completed", 5}}}},
            Json{{"type", "tool"},
                 {"id", "call_err"},
                 {"name", "write"},
                 {"state",
                  {{"status", "error"},
                   {"input", {{"path", "c.txt"}}},
                   {"error", {{"type", "Tool.Error"}, {"message", "denied"}}}}},
                 {"time", {{"created", 5}}}}})}};
  const auto decoded = decode<sm::Info>(assistant);
  REQUIRE(decoded.hasValue());
  REQUIRE(recent::messageToText(decoded.value()) ==
          "[Assistant]: Thinking\n"
          "[Assistant tool call]: grep({\"pattern\":\"x\")\n"
          "[Assistant tool call]: read({\"limit\":2,\"path\":\"a.txt\"})\n"
          "[Assistant tool call]: read({\"path\":\"b.txt\"})\n"
          "[Tool result]: ok\n[Attached image/png: shot.png]\n"
          "[Assistant tool call]: write({\"path\":\"c.txt\"})\n"
          "[Tool error]: denied");

  const Json reasoningOnly = {{"type", "assistant"},
                              {"id", "msg_r"},
                              {"time", {{"created", 1}}},
                              {"agent", "build"},
                              {"model", {{"id", "m"}, {"providerID", "p"}}},
                              {"content", Json::array({Json{{"type", "reasoning"}, {"text", "secret"}}})}};
  const auto reasoning = decode<sm::Info>(reasoningOnly);
  REQUIRE(reasoning.hasValue());
  REQUIRE(recent::messageToText(reasoning.value()).empty());
}

TEST_CASE("session recent text leaves compaction, system and state messages empty", "[session-recent-text]") {
  const std::vector<Json> values = {
      {{"type", "system"}, {"id", "msg_sys"}, {"time", {{"created", 1}}}, {"text", "update"}},
      {{"type", "agent-switched"}, {"id", "msg_ag"}, {"time", {{"created", 1}}}, {"agent", "build"}},
      {{"type", "model-switched"},
       {"id", "msg_mo"},
       {"time", {{"created", 1}}},
       {"model", {{"id", "m"}, {"providerID", "p"}}}},
      {{"type", "idle"}, {"id", "msg_idle"}, {"time", {{"created", 1}}}, {"outcome", "succeeded"}},
      {{"type", "compaction"},
       {"id", "msg_c"},
       {"time", {{"created", 1}}},
       {"status", "running"},
       {"reason", "auto"},
       {"summary", "s"}},
  };
  for (const Json &value : values) {
    const auto decoded = decode<sm::Info>(value);
    REQUIRE(decoded.hasValue());
    REQUIRE(recent::messageToText(decoded.value()).empty());
  }
}
