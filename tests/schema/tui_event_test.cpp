#include <catch2/catch_test_macros.hpp>

#include "schema/tui_event.hpp"

using namespace lazycode::schema;
namespace tui = lazycode::schema::tui_event;

TEST_CASE("tui prompt append and command execute round-trip", "[tui-event]") {
  const Json append = {{"text", "hello"}};
  const auto decodedAppend = tui::events::PromptAppend().decodeData(append);
  REQUIRE(decodedAppend.hasValue());
  REQUIRE(tui::events::PromptAppend().encodeData(decodedAppend.value()) == append);

  for (const char *command : {"session.new", "any.custom.command"}) {
    const Json value = {{"command", command}};
    const auto decoded = tui::events::CommandExecute().decodeData(value);
    REQUIRE(decoded.hasValue());
    REQUIRE(tui::events::CommandExecute().encodeData(decoded.value()) == value);
  }
}

TEST_CASE("tui toast show defaults its duration and validates its variant", "[tui-event]") {
  const Json withoutDuration = {{"message", "Done"}, {"variant", "success"}};
  const auto decoded = tui::events::ToastShow().decodeData(withoutDuration);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value()["duration"] == Json(tui::defaultToastDuration));
  REQUIRE_FALSE(decoded.value().contains("title"));

  const Json withDuration = {{"title", "Hi"}, {"message", "Done"}, {"variant", "error"}, {"duration", 2500}};
  const auto decodedFull = tui::events::ToastShow().decodeData(withDuration);
  REQUIRE(decodedFull.hasValue());
  REQUIRE(tui::events::ToastShow().encodeData(decodedFull.value()) == withDuration);

  Json bad = withDuration;
  bad["duration"] = 0;
  REQUIRE_FALSE(tui::events::ToastShow().decodeData(bad).hasValue());
  bad = withDuration;
  bad["variant"] = "shouting";
  REQUIRE_FALSE(tui::events::ToastShow().decodeData(bad).hasValue());
  bad = withDuration;
  bad.erase("message");
  REQUIRE_FALSE(tui::events::ToastShow().decodeData(bad).hasValue());
}

TEST_CASE("tui session select round-trips and inventories", "[tui-event]") {
  const Json value = {{"sessionID", "ses_test"}};
  const auto decoded = tui::events::SessionSelect().decodeData(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(tui::events::SessionSelect().encodeData(decoded.value()) == value);
  REQUIRE(tui::events::Definitions().size() == 4);
}
