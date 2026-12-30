#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/cross_session.hpp"

using lazycode::schema::Json;
using namespace lazycode::schema::cross_session;

TEST_CASE("decodes session origin metadata leniently", "[cross-session]") {
  CHECK(originKey == "sessionOrigin");

  const auto decoded = decodeOrigin(Json{{"sessionOrigin", Json{{"sessionID", "ses_sender"}}}, {"other", true}});
  REQUIRE(decoded.has_value());
  CHECK(decoded->sessionID == "ses_sender");

  const auto minimal = decodeOrigin(Json{{"sessionOrigin", Json{{"sessionID", "ses"}}}});
  REQUIRE(minimal.has_value());
  CHECK(minimal->sessionID == "ses");

  CHECK_FALSE(decodeOrigin(Json::object()).has_value());
  CHECK_FALSE(decodeOrigin(Json(nullptr)).has_value());
  CHECK_FALSE(decodeOrigin(Json::array()).has_value());
  CHECK_FALSE(decodeOrigin(Json{{"sessionOrigin", "ses_sender"}}).has_value());
  CHECK_FALSE(decodeOrigin(Json{{"sessionOrigin", Json::array()}}).has_value());
  CHECK_FALSE(decodeOrigin(Json{{"sessionOrigin", Json::object()}}).has_value());
  CHECK_FALSE(decodeOrigin(Json{{"sessionOrigin", Json{{"sessionID", 1}}}}).has_value());
  CHECK_FALSE(decodeOrigin(Json{{"sessionOrigin", Json{{"sessionID", ""}}}}).has_value());
  CHECK_FALSE(decodeOrigin(Json{{"sessionOrigin", Json{{"sessionID", "msg_1"}}}}).has_value());
}

TEST_CASE("builds origin metadata and the cross-session notice", "[cross-session]") {
  CHECK(metadata("ses_sender") == Json{{"sessionOrigin", Json{{"sessionID", "ses_sender"}}}});
  CHECK(noticeText("ses_sender") ==
        "[From session ses_sender — respond normally here, do not reply back unless asked]");
}

TEST_CASE("prepends the origin notice before user messages from another session", "[cross-session]") {
  const Json system = Json{{"role", "system"}, {"content", Json::array({Json{{"type", "text"}, {"text", "sys"}}})}};
  const Json plainUser =
      Json{{"role", "user"}, {"metadata", Json{{"other", 1}}}, {"content", Json::array({Json{{"type", "text"}, {"text", "plain"}}})}};
  const Json fromOther = Json{{"role", "user"},
                              {"metadata", Json{{"sessionOrigin", Json{{"sessionID", "ses_sender"}}}, {"keep", "yes"}}},
                              {"content", Json::array({Json{{"type", "text"}, {"text", "hi"}}})}};
  const Json assistantWithOrigin = Json{
      {"role", "assistant"},
      {"metadata", Json{{"sessionOrigin", Json{{"sessionID", "ses_sender"}}}}},
      {"content", Json::array({Json{{"type", "text"}, {"text", "answer"}}})}};
  const Json badMetadataUser = Json{
      {"role", "user"},
      {"metadata", Json{{"sessionOrigin", Json{{"sessionID", "not-a-session"}}}}},
      {"content", Json::array({Json{{"type", "text"}, {"text", "bad"}}})}};
  const Json fromSecond = Json{{"role", "user"},
                               {"metadata", Json{{"sessionOrigin", Json{{"sessionID", "ses_second"}}}}},
                               {"content", Json::array({Json{{"type", "text"}, {"text", "again"}}})}};

  const std::vector<Json> messages = {system, plainUser, fromOther, assistantWithOrigin, badMetadataUser, fromSecond};
  const std::vector<Json> updated = notice(messages);
  REQUIRE(updated.size() == 8);

  CHECK(updated[0] == system);
  CHECK(updated[1] == plainUser);
  CHECK(updated[2] ==
        Json{{"role", "user"},
             {"content", Json::array({Json{{"type", "text"},
                                           {"text", "[From session ses_sender — respond normally here, do not reply back "
                                                    "unless asked]"}}})}});
  // The original message and its metadata are preserved after the notice.
  CHECK(updated[3] == fromOther);
  CHECK(updated[4] == assistantWithOrigin);
  CHECK(updated[5] == badMetadataUser);
  CHECK(updated[6] ==
        Json{{"role", "user"},
             {"content", Json::array({Json{{"type", "text"},
                                           {"text", "[From session ses_second — respond normally here, do not reply back "
                                                    "unless asked]"}}})}});
  CHECK(updated[7] == fromSecond);

  const std::vector<Json> nonObjects = {Json("text"), Json(nullptr), Json::array()};
  CHECK(notice(nonObjects) == nonObjects);
}

TEST_CASE("validates cross-session create input", "[cross-session]") {
  const auto empty = decodeCreateInput(Json::object());
  REQUIRE(empty.has_value());
  CHECK_FALSE(empty->title.has_value());
  CHECK_FALSE(empty->directory.has_value());
  CHECK_FALSE(empty->agent.has_value());
  CHECK_FALSE(empty->model.has_value());
  CHECK_FALSE(empty->prompt.has_value());

  const Json valid = Json{{"title", "T"},
                          {"directory", "/repo"},
                          {"agent", "build"},
                          {"model", "provider/model#fast"},
                          {"prompt", "hi"},
                          {"ignored", 1}};
  const auto decoded = decodeCreateInput(valid);
  REQUIRE(decoded.has_value());
  CHECK(decoded->title == "T");
  CHECK(decoded->directory == "/repo");
  CHECK(decoded->agent == "build");
  CHECK(decoded->model == "provider/model#fast");
  CHECK(decoded->prompt == "hi");

  for (const char *key : {"title", "directory", "agent", "model", "prompt"}) {
    CHECK_FALSE(decodeCreateInput(Json{{key, ""}}).has_value());
    CHECK_FALSE(decodeCreateInput(Json{{key, nullptr}}).has_value());
    CHECK_FALSE(decodeCreateInput(Json{{key, 1}}).has_value());
  }
  CHECK_FALSE(decodeCreateInput(Json(nullptr)).has_value());
  CHECK_FALSE(decodeCreateInput(Json::array()).has_value());
}

TEST_CASE("validates cross-session prompt input", "[cross-session]") {
  const auto valid = decodePromptInput(Json{{"sessionID", "ses_target"}, {"text", "hello"}});
  REQUIRE(valid.has_value());
  CHECK(valid->sessionID == "ses_target");
  CHECK(valid->text == "hello");
  CHECK_FALSE(valid->queue.has_value());

  const auto queued = decodePromptInput(Json{{"sessionID", "ses_target"}, {"text", "hello"}, {"queue", true}});
  REQUIRE(queued.has_value());
  CHECK(queued->queue == std::optional<bool>(true));
  const auto steered = decodePromptInput(Json{{"sessionID", "ses_target"}, {"text", "hello"}, {"queue", false}});
  REQUIRE(steered.has_value());
  CHECK(steered->queue == std::optional<bool>(false));

  CHECK_FALSE(decodePromptInput(Json::object()).has_value());
  CHECK_FALSE(decodePromptInput(Json(nullptr)).has_value());
  CHECK_FALSE(decodePromptInput(Json::array()).has_value());
  CHECK_FALSE(decodePromptInput(Json{{"sessionID", "bad"}, {"text", "hello"}}).has_value());
  CHECK_FALSE(decodePromptInput(Json{{"sessionID", "ses_target"}, {"text", ""}}).has_value());
  CHECK_FALSE(decodePromptInput(Json{{"sessionID", "ses_target"}}).has_value());
  CHECK_FALSE(decodePromptInput(Json{{"text", "hello"}}).has_value());
  CHECK_FALSE(decodePromptInput(Json{{"sessionID", "ses_target"}, {"text", "hello"}, {"queue", "yes"}}).has_value());
}

TEST_CASE("keeps the exact cross-session tool descriptions", "[cross-session]") {
  CHECK(descriptions::create.ends_with("not session prompting tools."));
  CHECK(descriptions::prompt.find("Send a user-requested instruction to another independent session") == 0);
  CHECK(descriptions::prompt.ends_with("explicitly requested cross-session workflow."));
}
