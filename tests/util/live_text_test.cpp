#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/session_message.hpp"
#include "util/live_text.hpp"

using namespace lazycode::schema;
using namespace lazycode::util::live_text;

namespace {

session_message::ID id() { return "msg_live_text_test"; }

session_message::AssistantText text(const std::string &value) {
  return session_message::AssistantText{.text = value};
}

session_message::Info message(std::vector<session_message::AssistantContent> content) {
  return session_message::Assistant{
      .base = {.id = id(), .metadata = std::nullopt, .time = {.created = 0}},
      .agent = "build",
      .model = model::Ref{"model", "provider", std::nullopt},
      .credentialID = std::nullopt,
      .content = std::move(content),
      .snapshot = std::nullopt,
      .finish = std::nullopt,
      .rawFinish = std::nullopt,
      .native = std::nullopt,
      .cost = std::nullopt,
      .tokens = std::nullopt,
      .error = std::nullopt,
      .retry = std::nullopt,
      .time = {.created = 0},
  };
}

const session_message::Assistant &assistant(const session_message::Info &value) {
  return std::get<session_message::Assistant>(value);
}

}  // namespace

TEST_CASE("adds the text streamed so far to the open text part until it ends", "[live-text]") {
  const auto running = message({text("")});
  set(id(), "");
  append(id(), "Hel");
  REQUIRE(std::get<session_message::AssistantText>(assistant(overlay(running)).content[0]).text == "Hel");
  append(id(), "lo");
  REQUIRE(std::get<session_message::AssistantText>(assistant(overlay(running)).content[0]).text == "Hello");

  clear(id());
  REQUIRE(overlay(running) == running);
  append(id(), "ignored");
  REQUIRE(overlay(running) == running);
}

TEST_CASE("overlays only the last text part", "[live-text]") {
  const auto running = message({text("First"), text("")});
  set(id(), "");
  append(id(), "Second");
  const auto overlaid = overlay(running);
  const auto &content = assistant(overlaid).content;
  REQUIRE(std::get<session_message::AssistantText>(content[0]).text == "First");
  REQUIRE(std::get<session_message::AssistantText>(content[1]).text == "Second");

  clear(id());
  REQUIRE(overlay(running) == running);
}
