#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "util/shell_result.hpp"

namespace {

namespace shell = lazycode::schema::shell;

shell::Info info(shell::Status status) {
  shell::Info out;
  out.id = "sh_result";
  out.status = status;
  out.command = "work";
  out.cwd = "/tmp";
  out.shell = "/bin/sh";
  out.file = "/tmp/sh_result.out";
  out.metadata = {};
  out.time = shell::Time{0, 1};
  return out;
}

}  // namespace

TEST_CASE("names the output file and the shell even when the output fits", "[shell-result]") {
  const auto result = lazycode::util::shell_result::interrupted(
      {info(shell::Status::killed), lazycode::util::shell_result::Capture{"partial\n", false, std::nullopt}});
  REQUIRE(result.output == "partial");
  REQUIRE(result.notice == "[full output saved to /tmp/sh_result.out]\n\nCommand interrupted by the user (shell ID: sh_result).");
  REQUIRE(result.message == "partial\n\n[full output saved to /tmp/sh_result.out]\n\nCommand interrupted by the user (shell ID: sh_result).");
}

TEST_CASE("keeps a truncated tail's own notice", "[shell-result]") {
  const std::string text = "tail\n\n[showing lines 9-10 of 10; full output saved to /tmp/sh_result.out]";
  const auto result = lazycode::util::shell_result::interrupted(
      {info(shell::Status::killed), lazycode::util::shell_result::Capture{text, true, std::nullopt}});
  REQUIRE(result.output == text);
  REQUIRE(result.notice == "Command interrupted by the user (shell ID: sh_result).");
  REQUIRE(result.message == text + "\n\nCommand interrupted by the user (shell ID: sh_result).");
}

TEST_CASE("says once that there was no output, and that a command still stopping is not done", "[shell-result]") {
  const auto result = lazycode::util::shell_result::interrupted(
      {info(shell::Status::running), lazycode::util::shell_result::Capture{"", false, std::nullopt}});
  REQUIRE(result.output == "");
  REQUIRE(result.notice ==
          "[no output; output file: /tmp/sh_result.out]\n\nCommand interrupted by the user (shell ID: sh_result); it is still being stopped.");
  REQUIRE(result.message ==
          "[no output; output file: /tmp/sh_result.out]\n\nCommand interrupted by the user (shell ID: sh_result); it is still being stopped.");
}

TEST_CASE("reports a command killed without an exit code or signal of its own", "[shell-result]") {
  const auto lost = lazycode::util::shell_result::output(
      {info(shell::Status::killed),
       lazycode::util::shell_result::Capture{"partial\n", false, "Command was killed: the process daemon stopped"}});
  REQUIRE(lazycode::util::shell_result::notice(lost) ==
          std::optional<std::string>("Command was killed: the process daemon stopped"));
  const auto meta = lazycode::util::shell_result::metadata(lost);
  REQUIRE(meta.at("killed") == true);
}

TEST_CASE("keeps a removed command's result unchanged", "[shell-result]") {
  const auto removed =
      lazycode::util::shell_result::output({info(shell::Status::killed), std::nullopt});
  REQUIRE(removed.output == lazycode::util::shell_result::unavailable().output);
  REQUIRE(removed.truncated == false);
  REQUIRE_FALSE(removed.exit.has_value());
  REQUIRE_FALSE(removed.signal.has_value());
  REQUIRE_FALSE(removed.timeout.has_value());
  REQUIRE_FALSE(removed.killed.has_value());
  REQUIRE_FALSE(lazycode::util::shell_result::notice(removed).has_value());
}
