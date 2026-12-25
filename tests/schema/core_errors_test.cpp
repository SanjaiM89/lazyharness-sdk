#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/filesystem_error.hpp"
#include "schema/mcp_errors.hpp"
#include "schema/session_errors.hpp"

using namespace lazycode::schema;

TEST_CASE("FileSystem.UnavailableError carries its message and tag", "[core-errors]") {
  const filesystem_error::UnavailableError error{"no execution plane"};
  const Json encoded = encode(error);
  REQUIRE(encoded == Json{{"_tag", "FileSystem.UnavailableError"}, {"message", "no execution plane"}});
  REQUIRE(decode<filesystem_error::UnavailableError>(encoded).value() == error);
  REQUIRE_FALSE(decode<filesystem_error::UnavailableError>(Json{{"_tag", "FileSystem.Other"}}).hasValue());
  REQUIRE_FALSE(
      decode<filesystem_error::UnavailableError>(Json{{"_tag", "FileSystem.UnavailableError"}}).hasValue());
}

TEST_CASE("MCP errors round-trip their tags and fields", "[core-errors]") {
  const mcp_errors::NeedsAuthError needs{"docs", "sign in first"};
  const mcp_errors::InvalidConfigError invalid{"docs", "bad command"};
  const mcp_errors::ConnectError answered{"docs", "refused", mcp_errors::Refusal::answered};
  const mcp_errors::ConnectError missing{"docs", "not found", mcp_errors::Refusal::missing};
  const mcp_errors::ConnectError plain{"docs", "failed", std::nullopt};
  const mcp_errors::SkillMismatchError mismatch{"skill://docs/a", mcp_errors::SkillCheck::digest, "digest differs"};

  REQUIRE(encode(needs) ==
          Json{{"_tag", "MCP.NeedsAuthError"}, {"server", "docs"}, {"message", "sign in first"}});
  REQUIRE(decode<mcp_errors::NeedsAuthError>(encode(needs)).value() == needs);
  REQUIRE(encode(invalid) == Json{{"_tag", "MCP.InvalidConfigError"},
                                  {"server", "docs"},
                                  {"message", "bad command"}});
  REQUIRE(decode<mcp_errors::InvalidConfigError>(encode(invalid)).value() == invalid);

  REQUIRE(encode(answered) == Json{{"_tag", "MCP.ConnectError"},
                                   {"server", "docs"},
                                   {"message", "refused"},
                                   {"refusal", "answered"}});
  REQUIRE(decode<mcp_errors::ConnectError>(encode(answered)).value() == answered);
  REQUIRE(encode(missing)["refusal"] == "missing");
  REQUIRE(decode<mcp_errors::ConnectError>(encode(missing)).value() == missing);
  REQUIRE_FALSE(encode(plain).contains("refusal"));
  REQUIRE(decode<mcp_errors::ConnectError>(encode(plain)).value() == plain);
  REQUIRE_FALSE(decode<mcp_errors::ConnectError>(
                   Json{{"_tag", "MCP.ConnectError"},
                        {"server", "docs"},
                        {"message", "failed"},
                        {"refusal", "maybe"}})
                   .hasValue());

  REQUIRE(encode(mismatch) == Json{{"_tag", "McpClient.SkillMismatchError"},
                                   {"uri", "skill://docs/a"},
                                   {"check", "digest"},
                                   {"message", "digest differs"}});
  REQUIRE(decode<mcp_errors::SkillMismatchError>(encode(mismatch)).value() == mismatch);
  for (const auto &[check, text] :
       {std::pair<mcp_errors::SkillCheck, const char *>{mcp_errors::SkillCheck::unlisted, "unlisted"},
        std::pair<mcp_errors::SkillCheck, const char *>{mcp_errors::SkillCheck::size, "size"},
        std::pair<mcp_errors::SkillCheck, const char *>{mcp_errors::SkillCheck::digest, "digest"},
        std::pair<mcp_errors::SkillCheck, const char *>{mcp_errors::SkillCheck::frontmatter, "frontmatter"}}) {
    REQUIRE(encode(check) == Json(text));
    REQUIRE(decode<mcp_errors::SkillCheck>(Json(text)).value() == check);
  }
  REQUIRE_FALSE(decode<mcp_errors::SkillCheck>("other").hasValue());
}

TEST_CASE("MCP connection lifecycle errors compute their messages", "[core-errors]") {
  const mcp_errors::SessionExpiredError expired{"docs"};
  const mcp_errors::RequestInterruptedError interrupted{"docs"};
  const mcp_errors::ReplyLostError lost{"docs"};

  REQUIRE(expired.message() == "MCP server session expired: docs");
  REQUIRE(interrupted.message() ==
          "MCP request to docs was interrupted when the connection was replaced");
  REQUIRE(lost.message() ==
          "MCP request to docs lost its reply: the response stream ended and could not be resumed");

  REQUIRE(encode(expired) == Json{{"_tag", "MCP.SessionExpiredError"}, {"server", "docs"}});
  REQUIRE(encode(interrupted) == Json{{"_tag", "MCP.RequestInterruptedError"}, {"server", "docs"}});
  REQUIRE(encode(lost) == Json{{"_tag", "MCP.ReplyLostError"}, {"server", "docs"}});
  REQUIRE(decode<mcp_errors::SessionExpiredError>(encode(expired)).value() == expired);
  REQUIRE(decode<mcp_errors::RequestInterruptedError>(encode(interrupted)).value() == interrupted);
  REQUIRE(decode<mcp_errors::ReplyLostError>(encode(lost)).value() == lost);
}

TEST_CASE("Session errors decode and encode every tagged variant", "[core-errors]") {
  namespace se = session_errors;
  const se::NotFoundError notFound{"ses_a"};
  const se::FolderNotFoundError folder{"C:/work"};
  const se::InvalidListCursorError cursor{};
  const se::MessageNotFoundError message{"ses_a", "msg_1"};
  const se::ForkEmptyError fork{"ses_a"};
  const se::MessageDecodeError decodeError{"ses_a", "msg_1"};
  const se::AgentNotFoundError agent{"ses_a", "build"};
  const se::StepFailedError step{
      session_error::Error{.type = "provider.rate-limit", .message = "Slow down", .status = 429}};
  const se::PromptConflictError prompt{"ses_a", "msg_1"};
  const se::SyntheticConflictError synthetic{"ses_a", "msg_2"};
  const se::AttachmentError attachment{"media:deadbeef", "missing"};
  const se::CompactionConflictError compaction{"ses_a", "msg_3"};
  const se::BusyError busy{"ses_a"};
  const se::InboxConflictError inbox{"ses_a", "msg_4"};
  const se::ShellStartError shell{"ses_a", "failed to wake"};
  const se::SkillNotFoundError skill{"docs"};
  const se::ClosedError closed{"ses_a"};

  REQUIRE(decode<se::NotFoundError>(encode(notFound)).value() == notFound);
  REQUIRE(decode<se::FolderNotFoundError>(encode(folder)).value() == folder);
  REQUIRE(decode<se::InvalidListCursorError>(encode(cursor)).value() == cursor);
  REQUIRE(decode<se::MessageNotFoundError>(encode(message)).value() == message);
  REQUIRE(decode<se::ForkEmptyError>(encode(fork)).value() == fork);
  REQUIRE(decode<se::MessageDecodeError>(encode(decodeError)).value() == decodeError);
  REQUIRE(decode<se::AgentNotFoundError>(encode(agent)).value() == agent);
  REQUIRE(decode<se::StepFailedError>(encode(step)).value() == step);
  REQUIRE(decode<se::PromptConflictError>(encode(prompt)).value() == prompt);
  REQUIRE(decode<se::SyntheticConflictError>(encode(synthetic)).value() == synthetic);
  REQUIRE(decode<se::AttachmentError>(encode(attachment)).value() == attachment);
  REQUIRE(decode<se::CompactionConflictError>(encode(compaction)).value() == compaction);
  REQUIRE(decode<se::BusyError>(encode(busy)).value() == busy);
  REQUIRE(decode<se::InboxConflictError>(encode(inbox)).value() == inbox);
  REQUIRE(decode<se::ShellStartError>(encode(shell)).value() == shell);
  REQUIRE(decode<se::SkillNotFoundError>(encode(skill)).value() == skill);
  REQUIRE(decode<se::ClosedError>(encode(closed)).value() == closed);

  REQUIRE(encode(cursor) == Json{{"_tag", "Session.InvalidListCursorError"}});
  REQUIRE(encode(attachment) == Json{{"_tag", "Session.AttachmentError"},
                                     {"uri", "media:deadbeef"},
                                     {"message", "missing"}});
  REQUIRE(encode(step) == Json{{"_tag", "Session.StepFailedError"},
                               {"error", {{"type", "provider.rate-limit"}, {"message", "Slow down"}, {"status", 429}}}});
}

TEST_CASE("Session errors expose computed messages without encoding them as fields", "[core-errors]") {
  namespace se = session_errors;
  REQUIRE(se::FolderNotFoundError{"C:/work"}.message() ==
          "Session folder C:/work no longer exists. Move this session to an existing folder with session.move or "
          "recreate it, then retry.");
  REQUIRE(se::InvalidListCursorError{}.message() == "Invalid cursor");
  REQUIRE(se::ForkEmptyError{"ses_a"}.message() == "Cannot fork empty session: ses_a");
  REQUIRE(se::MessageDecodeError{"ses_a", "msg_1"}.message() ==
          "Failed to decode message msg_1 in session ses_a");
  REQUIRE(se::AgentNotFoundError{"ses_a", "build"}.message() == "Agent not found: \"build\"");
  REQUIRE(se::StepFailedError{.error = {.type = "x", .message = "envelope text"}}.message() == "envelope text");
  REQUIRE(se::ClosedError{"ses_a"}.message() == "Session is closed and read-only: ses_a");

  REQUIRE(encode(se::ClosedError{"ses_a"}) == Json{{"_tag", "Session.ClosedError"}, {"sessionID", "ses_a"}});
  REQUIRE(encode(se::InvalidListCursorError{}) == Json{{"_tag", "Session.InvalidListCursorError"}});
}

TEST_CASE("Session errors validate IDs and tags", "[core-errors]") {
  namespace se = session_errors;
  REQUIRE_FALSE(decode<se::NotFoundError>(Json{{"_tag", "Session.NotFoundError"}, {"sessionID", "bad"}}).hasValue());
  REQUIRE_FALSE(
      decode<se::MessageNotFoundError>(Json{{"_tag", "Session.MessageNotFoundError"},
                                            {"sessionID", "ses_a"},
                                            {"messageID", "bad"}})
          .hasValue());
  REQUIRE_FALSE(
      decode<se::SyntheticConflictError>(Json{{"_tag", "Session.SyntheticConflictError"},
                                              {"sessionID", "ses_a"},
                                              {"inputID", "bad"}})
          .hasValue());
  REQUIRE_FALSE(
      decode<se::InboxConflictError>(Json{{"_tag", "Session.InboxConflictError"},
                                          {"sessionID", "ses_a"},
                                          {"inboxID", "bad"}})
          .hasValue());
  REQUIRE_FALSE(decode<se::ClosedError>(Json{{"_tag", "Session.BusyError"}, {"sessionID", "ses_a"}}).hasValue());
  REQUIRE_FALSE(decode<se::InvalidListCursorError>(Json{{"_tag", "Session.Other"}}).hasValue());
  REQUIRE_FALSE(decode<se::StepFailedError>(Json{{"_tag", "Session.StepFailedError"}}).hasValue());
  REQUIRE_FALSE(
      decode<se::StepFailedError>(Json{{"_tag", "Session.StepFailedError"}, {"error", Json::object()}}).hasValue());

  REQUIRE(decode<se::AgentNotFoundError>(
              Json{{"_tag", "Session.AgentNotFoundError"}, {"sessionID", "ses_a"}, {"agent", "custom/agent"}})
              .hasValue());
  REQUIRE(decode<se::SkillNotFoundError>(
              Json{{"_tag", "Session.SkillNotFoundError"}, {"skill", "custom skill"}})
              .hasValue());
}
