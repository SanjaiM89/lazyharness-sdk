#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "util/session_system_prompt.hpp"

TEST_CASE("renders the default system prompt instructions", "[session-system-prompt]") {
  const auto prompt = lazycode::util::session_system_prompt::make({"edit", "read", "shell"});
  REQUIRE(prompt.find("${OPENCODE_TOOL_GUIDANCE}") == std::string::npos);
  REQUIRE(prompt.find("Use the edit tool for targeted changes to existing text files") != std::string::npos);
  REQUIRE(prompt.find("Prefer dedicated tools over shell commands") != std::string::npos);
  REQUIRE(prompt.find("Use the write tool") == std::string::npos);
}

TEST_CASE("appends only guidance for present tools", "[session-system-prompt]") {
  const auto prompt = lazycode::util::session_system_prompt::render("before ${OPENCODE_TOOL_GUIDANCE} after", {"write"});
  REQUIRE(prompt.starts_with("before - Use the write tool to create files"));
  REQUIRE(prompt.ends_with(" after"));
  const auto none = lazycode::util::session_system_prompt::render("x${OPENCODE_TOOL_GUIDANCE}y", {});
  REQUIRE(none == "xy");
}
