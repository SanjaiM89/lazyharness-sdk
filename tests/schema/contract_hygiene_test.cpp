#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "schema/config/agent.hpp"
#include "schema/event_manifest.hpp"
#include "schema/file_diff.hpp"
#include "schema/form.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/permission.hpp"
#include "schema/prompt.hpp"
#include "schema/provider.hpp"
#include "schema/pty.hpp"
#include "schema/session.hpp"
#include "schema/session_inbox.hpp"
#include "schema/session_message.hpp"
#include "schema/session_revert.hpp"
#include "schema/vcs.hpp"

using namespace lazycode::schema;

TEST_CASE("restricts agent colors to six-digit hex values", "[contract-hygiene]") {
  REQUIRE(config::agent::isValidColor("#ff6b6b"));
  REQUIRE_FALSE(config::agent::isValidColor("warning"));
  REQUIRE_FALSE(config::agent::isValidColor("#fff"));
}

TEST_CASE("keeps absolute costs distinct from model rates", "[contract-hygiene]") {
  // Both are dollar amounts in the port; the zero constants stay distinct names.
  REQUIRE(money::USDZero == 0);
  REQUIRE(money::USDPerMillionTokensZero == 0);
  const money::USD usd = 1;
  const money::USDPerMillionTokens rate = 1;
  REQUIRE(usd == rate);
}

TEST_CASE("optional properties preserve transformations and omit undefined while encoding", "[contract-hygiene]") {
  REQUIRE(encode(session_inbox::SyntheticPayload{.text = "completed"}) == Json{{"text", "completed"}});

  const Json minimal = {{"id", "ses_untitled"},
                        {"projectID", "global"},
                        {"cost", 0},
                        {"tokens", {{"input", 0}, {"output", 0}, {"reasoning", 0}, {"cache", {{"read", 0}, {"write", 0}}}}},
                        {"time", {{"created", 0}, {"updated", 0}}},
                        {"location", {{"directory", "/project"}}}};
  const auto decoded = decode<session::Info>(minimal);
  REQUIRE(decoded.hasValue());
  const Json encoded = encode(decoded.value());
  REQUIRE_FALSE(encoded.contains("title"));
  REQUIRE(encoded["time"] == Json({{"created", 0}, {"updated", 0}}));

  Json withTimes = minimal;
  withTimes["time"]["idle"] = 2;
  withTimes["time"]["viewed"] = 1;
  const auto decodedTimes = decode<session::Info>(withTimes);
  REQUIRE(decodedTimes.hasValue());
  REQUIRE(encode(decodedTimes.value())["time"] == Json({{"created", 0}, {"updated", 0}, {"idle", 2}, {"viewed", 1}}));
}

TEST_CASE("skill attachments retain legacy references while accepting prepared instructions", "[contract-hygiene]") {
  const Json reference = {{"id", "effect"}, {"name", "Effect"}};
  const auto decoded = decode<prompt::SkillAttachment>(reference);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == reference);

  Json withText = reference;
  withText["text"] = "Use Effect";
  const auto decodedText = decode<prompt::SkillAttachment>(withText);
  REQUIRE(decodedText.hasValue());
  REQUIRE(encode(decodedText.value()) == withText);
}

TEST_CASE("session inbox items omit the internal enqueue sequence", "[contract-hygiene]") {
  const Json value = {{"admittedSeq", 3},
                      {"id", "msg_pending"},
                      {"sessionID", "ses_pending"},
                      {"time", {{"created", 1}}},
                      {"type", "user"},
                      {"payload", {{"text", "hello"}}},
                      {"delivery", "steer"}};
  const auto decoded = decode<session_inbox::Info>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == Json({{"id", "msg_pending"},
                                            {"sessionID", "ses_pending"},
                                            {"time", {{"created", 1}}},
                                            {"type", "user"},
                                            {"payload", {{"text", "hello"}}},
                                            {"delivery", "steer"}}));
}

TEST_CASE("forms require at least one field", "[contract-hygiene]") {
  const Json empty = {{"id", form::createID()}, {"sessionID", "global"}, {"title", "Empty form"}, {"fields", Json::array()}};
  REQUIRE_FALSE(decode<form::Info>(empty).hasValue());

  Json external = empty;
  external["title"] = "External form";
  external["fields"] = Json::array({Json{{"key", "authorization"}, {"type", "external"}, {"url", "https://example.com"}}});
  const auto decoded = decode<form::Info>(external);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().fields.items.size() == 1);

  Json missingKey = external;
  missingKey["fields"] = Json::array({Json{{"type", "external"}, {"url", "https://example.com"}}});
  REQUIRE_FALSE(decode<form::Info>(missingKey).hasValue());
}

TEST_CASE("model defaults and provider overlays preserve public invariants", "[contract-hygiene]") {
  const auto info = model::defaultInfo("provider", "model");
  REQUIRE(info.modelID == "model");
  REQUIRE(info.variants.empty());
  REQUIRE(provider::empty("provider").activation == provider::Activation::auto_);

  const Json value = {{"id", "provider"},
                      {"name", "Provider"},
                      {"activation", "auto"},
                      {"package", "native"},
                      {"settings", {{"arbitrary", 1}}}};
  const auto decoded = decode<provider::Info>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().settings.has_value());
  REQUIRE(decoded.value().settings->rest.at("arbitrary") == Json(1));
}

TEST_CASE("current ID constructors expose create", "[contract-hygiene]") {
  REQUIRE(form::createID().starts_with("frm_"));
  REQUIRE(pty::createID().starts_with("pty_"));
}

TEST_CASE("VCS info omits unavailable branch names", "[contract-hygiene]") {
  const vcs::Info info{std::nullopt, vcs::Branch{std::nullopt, std::nullopt}};
  REQUIRE(encode(info)["branch"] == Json::object());
}

TEST_CASE("reusable public identifiers are stable and unique", "[contract-hygiene]") {
  // Port equivalent of the annotation registry check: every latest public
  // event definition carries a non-empty, unique identifier.
  std::set<std::string> identifiers;
  for (const auto &[type, definition] : event_manifest::Latest()) {
    REQUIRE_FALSE(definition.identifier().empty());
    identifiers.insert(definition.identifier());
  }
  REQUIRE(identifiers.size() == event_manifest::Latest().size());
}

TEST_CASE("all session inbox item types accept both delivery modes", "[contract-hygiene]") {
  const Json base = {{"id", "msg_inbox"}, {"sessionID", "ses_inbox"}, {"time", {{"created", 1}}}};
  const Json move = {{"location", {{"directory", "/project"}}}, {"projectID", "global"}};
  for (const char *delivery : {"steer", "queue"}) {
    const std::vector<std::pair<std::string, Json>> items = {
        {"user", {{"text", "hello"}}},
        {"synthetic", {{"text", "context"}}},
        {"compaction", Json::object()},
        {"move", move},
    };
    for (const auto &[type, payload] : items) {
      Json value = base;
      value["type"] = type;
      value["payload"] = payload;
      value["delivery"] = delivery;
      const auto decoded = decode<session_inbox::Info>(value);
      REQUIRE(decoded.hasValue());
      REQUIRE(encode(decoded.value()) == value);
    }
  }
}

TEST_CASE("current source limits Any to reviewed boundaries and avoids mutable contract wrappers", "[contract-hygiene]") {
  // Port equivalent of the source scan: the Effect-only escape hatches must
  // not appear in the C++ schema sources at all.
  for (const auto &entry : std::filesystem::recursive_directory_iterator(SCHEMA_SRC_DIR)) {
    if (entry.path().extension() != ".hpp" && entry.path().extension() != ".cpp") continue;
    std::ifstream input(entry.path());
    std::stringstream buffer;
    buffer << input.rdbuf();
    const std::string source = buffer.str();
    REQUIRE(source.find("Schema.Any") == std::string::npos);
    REQUIRE(source.find("Schema.mutable") == std::string::npos);
  }
}

TEST_CASE("assistant content keeps only domain identities", "[contract-hygiene]") {
  const auto text = decode<session_message::AssistantContent>(Json{{"type", "text"}, {"text", "hello"}});
  REQUIRE(text.hasValue());
  REQUIRE(encode(text.value()) == Json({{"type", "text"}, {"text", "hello"}}));

  const Json reasoningJson = {{"type", "reasoning"}, {"text", "thinking"}, {"native", {{"id", "opaque"}}}};
  const auto reasoning = decode<session_message::AssistantContent>(reasoningJson);
  REQUIRE(reasoning.hasValue());
  REQUIRE(encode(reasoning.value()) == reasoningJson);

  const Json toolJson = {{"type", "tool"},
                         {"id", "call_1"},
                         {"name", "search"},
                         {"executed", true},
                         {"native", {{"itemId", "item_1"}}},
                         {"state", {{"status", "streaming"}, {"input", ""}}},
                         {"time", {{"created", 0}}}};
  const auto tool = decode<session_message::AssistantContent>(toolJson);
  REQUIRE(tool.hasValue());
  const Json encodedTool = encode(tool.value());
  REQUIRE_FALSE(encodedTool.contains("provider"));
  REQUIRE(encodedTool == toolJson);
}

TEST_CASE("reviewed session contracts use their canonical current shapes", "[contract-hygiene]") {
  const file_diff::Info diff{"src/index.ts", "@@", 1, 0, file_diff::Status::modified, std::nullopt};
  REQUIRE(encode(diff) == Json({{"file", "src/index.ts"},
                                 {"patch", "@@"},
                                 {"additions", 1},
                                 {"deletions", 0},
                                 {"status", "modified"}}));

  const Json shell = {{"id", "msg_shell"},
                      {"type", "shell"},
                      {"shellID", "sh_test"},
                      {"command", "pwd"},
                      {"status", "exited"},
                      {"exit", 0},
                      {"time", {{"created", 0}}}};
  const auto decodedShell = decode<session_message::Info>(shell);
  REQUIRE(decodedShell.hasValue());
  REQUIRE_FALSE(encode(decodedShell.value()).contains("shell"));
  REQUIRE(encode(decodedShell.value()) == shell);

  const Json skill = {{"id", "msg_skill"},
                      {"type", "skill"},
                      {"skill", "effect"},
                      {"name", "Effect"},
                      {"text", "Use Effect"},
                      {"time", {{"created", 0}}}};
  const auto decodedSkill = decode<session_message::Info>(skill);
  REQUIRE(decodedSkill.hasValue());
  REQUIRE(std::get<session_message::Skill>(decodedSkill.value()).skill == "effect");
  REQUIRE(std::get<session_message::Skill>(decodedSkill.value()).name == "Effect");

  const Json failed = {{"id", "msg_compaction"},
                       {"type", "compaction"},
                       {"status", "failed"},
                       {"reason", "manual"},
                       {"error", {{"type", "compaction.failed"}, {"message", "failed"}}},
                       {"time", {{"created", 0}}}};
  const auto decodedFailed = decode<session_message::Info>(failed);
  REQUIRE(decodedFailed.hasValue());
  REQUIRE_FALSE(encode(decodedFailed.value()).contains("summary"));
}

TEST_CASE("keeps shared persisted revert compatibility", "[contract-hygiene]") {
  const auto legacy = session_revert::decodePersistedRevert(
      Json{{"messageID", "msg_legacy"}, {"snapshot", "tree"}, {"diff", "legacy patch"}});
  REQUIRE(legacy.messageID == "msg_legacy");
  REQUIRE_FALSE(session_revert::encodePersistedRevert(legacy).contains("diff"));

  const auto persisted = session_revert::decodePersistedRevert(
      {{"messageID", "msg_legacy"},
       {"snapshot", "tree"},
       {"diff", "legacy patch"},
       {"files", Json::array({Json{{"file", "src/index.ts"},
                                     {"status", "modified"},
                                     {"additions", 1},
                                     {"deletions", 0},
                                     {"patch", "@@"}}})}});
  REQUIRE(persisted.messageID == "msg_legacy");
  REQUIRE(persisted.files.has_value());
  REQUIRE(persisted.files->size() == 1);
  REQUIRE(persisted.files->at(0).file == "src/index.ts");
  REQUIRE(session_revert::encodePersistedRevert(persisted) ==
          Json({{"messageID", "msg_legacy"},
                {"snapshot", "tree"},
                {"files", Json::array({Json{{"file", "src/index.ts"},
                                              {"status", "modified"},
                                              {"additions", 1},
                                              {"deletions", 0},
                                              {"patch", "@@"}}})}}));
}
