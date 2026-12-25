#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>

#include "schema/environment_path.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::environment_path;
using lazycode::Result;

namespace {

using Rules = lazycode::util::media::PathFlavor;

bool onWindowsHost() {
#if defined(_WIN32)
  return true;
#else
  return false;
#endif
}

bool isNotFound(const Result<std::optional<Parsed>, Error> &result) {
  return !result.hasValue() && std::holds_alternative<NotFound>(result.error());
}

bool isNotAbsolute(const Result<std::optional<Parsed>, Error> &result) {
  return !result.hasValue() && std::holds_alternative<NotAbsolute>(result.error());
}

std::optional<std::string> homeAt(std::string value) { return value; }

std::optional<std::string> noHome() { return std::nullopt; }

}  // namespace

TEST_CASE("parse \"local:/tmp/out.txt\"", "[environment-path]") {
  CHECK(parse("local:/tmp/out.txt") == std::optional<Parsed>(Parsed{"local", "/tmp/out.txt"}));
}

TEST_CASE("parse \"local:~/notes.md\"", "[environment-path]") {
  CHECK(parse("local:~/notes.md") == std::optional<Parsed>(Parsed{"local", "~/notes.md"}));
}

TEST_CASE("parse \"wrk_01JXYZ:/workspace/app.ts\"", "[environment-path]") {
  CHECK(parse("wrk_01JXYZ:/workspace/app.ts") ==
        std::optional<Parsed>(Parsed{"wrk_01JXYZ", "/workspace/app.ts"}));
}

TEST_CASE("parse \"wrk_:/x\"", "[environment-path]") { CHECK_FALSE(parse("wrk_:/x").has_value()); }

TEST_CASE("parse \"local:relative\"", "[environment-path]") { CHECK_FALSE(parse("local:relative").has_value()); }

TEST_CASE("local() escapes environment-shaped paths", "[environment-path]") {
  CHECK(local("local:/tmp") == "./local:/tmp");
  CHECK(local("wrk_1:/app") == "./wrk_1:/app");
  CHECK(local("gpu:/work") == "./gpu:/work");
  CHECK(local("src/index.ts") == "src/index.ts");
  CHECK(local("gpu:/work", true) == "gpu:/work");
}

TEST_CASE("parse \"gpu:/work/train.py\"", "[environment-path]") {
  CHECK(parse("gpu:/work/train.py") == std::optional<Parsed>(Parsed{"gpu", "/work/train.py"}));
}

TEST_CASE("parse \"gpu:/work/../a\"", "[environment-path]") {
  CHECK(parse("gpu:/work/../a") == std::optional<Parsed>(Parsed{"gpu", "/work/../a"}));
}

TEST_CASE("parse \"gpu-2:/x\"", "[environment-path]") {
  CHECK(parse("gpu-2:/x") == std::optional<Parsed>(Parsed{"gpu-2", "/x"}));
}

TEST_CASE("parse \"gpu:/a//b\"", "[environment-path]") {
  CHECK(parse("gpu:/a//b") == std::optional<Parsed>(Parsed{"gpu", "/a//b"}));
}

TEST_CASE("parse \"gpu:/\"", "[environment-path]") {
  CHECK(parse("gpu:/") == std::optional<Parsed>(Parsed{"gpu", "/"}));
}

TEST_CASE("parse \"gpu:~/notes\"", "[environment-path]") {
  CHECK(parse("gpu:~/notes") == std::optional<Parsed>(Parsed{"gpu", "~/notes"}));
}

TEST_CASE("parse \"gpu:~\"", "[environment-path]") {
  CHECK(parse("gpu:~") == std::optional<Parsed>(Parsed{"gpu", "~"}));
}

TEST_CASE("parse \"local:/x\"", "[environment-path]") {
  CHECK(parse("local:/x") == std::optional<Parsed>(Parsed{"local", "/x"}));
}

TEST_CASE("parse \"C:/Users/x\"", "[environment-path]") { CHECK_FALSE(parse("C:/Users/x").has_value()); }

TEST_CASE("parse \"C:\\\\x\"", "[environment-path]") { CHECK_FALSE(parse("C:\\x").has_value()); }

TEST_CASE("parse \"skill://thing\"", "[environment-path]") { CHECK_FALSE(parse("skill://thing").has_value()); }

TEST_CASE("parse \"https://host/x\"", "[environment-path]") { CHECK_FALSE(parse("https://host/x").has_value()); }

TEST_CASE("parse \"gpu:relative\"", "[environment-path]") { CHECK_FALSE(parse("gpu:relative").has_value()); }

TEST_CASE("parse \"gpu:\"", "[environment-path]") { CHECK_FALSE(parse("gpu:").has_value()); }

TEST_CASE("parse \"/plain/path\"", "[environment-path]") { CHECK_FALSE(parse("/plain/path").has_value()); }

TEST_CASE("parse \"relative/a:b/c\"", "[environment-path]") { CHECK_FALSE(parse("relative/a:b/c").has_value()); }

TEST_CASE("parse \":only\"", "[environment-path]") { CHECK_FALSE(parse(":only").has_value()); }

TEST_CASE("parse \"todo:list.txt\"", "[environment-path]") { CHECK_FALSE(parse("todo:list.txt").has_value()); }

TEST_CASE("parse \"win:C:\\\\Users\\\\app\"", "[environment-path]") {
  CHECK(parse("win:C:\\Users\\app") == std::optional<Parsed>(Parsed{"win", "C:\\Users\\app"}));
}

TEST_CASE("parse \"win:C:/Users/app\"", "[environment-path]") {
  CHECK(parse("win:C:/Users/app") == std::optional<Parsed>(Parsed{"win", "C:/Users/app"}));
}

TEST_CASE("parse \"win:~/app\"", "[environment-path]") {
  CHECK(parse("win:~/app") == std::optional<Parsed>(Parsed{"win", "~/app"}));
}

TEST_CASE("parse \"win:C:relative\"", "[environment-path]") { CHECK_FALSE(parse("win:C:relative").has_value()); }

TEST_CASE("parse \"win:\\\\\\\\server\\\\share\"", "[environment-path]") {
  CHECK(parse("win:\\\\server\\share") == std::optional<Parsed>(Parsed{"win", "\\\\server\\share"}));
}

TEST_CASE("parse \"win:\\\\foo\"", "[environment-path]") {
  CHECK(parse("win:\\foo") == std::optional<Parsed>(Parsed{"win", "\\foo"}));
}

TEST_CASE("parse \"wrk_box:C:\\\\x\"", "[environment-path]") { CHECK_FALSE(parse("wrk_box:C:\\x").has_value()); }

TEST_CASE("parse \"C:\\\\Users\\\\app\"", "[environment-path]") { CHECK_FALSE(parse("C:\\Users\\app").has_value()); }

TEST_CASE("reads a drive or UNC path on this server as an environment path only on a Windows host",
          "[environment-path]") {
  const bool windows = onWindowsHost();
  if (windows) {
    CHECK(parse("local:C:\\x") == std::optional<Parsed>(Parsed{"local", "C:\\x"}));
    CHECK(parse("local:\\\\server\\share\\x") ==
          std::optional<Parsed>(Parsed{"local", "\\\\server\\share\\x"}));
  } else {
    CHECK_FALSE(parse("local:C:\\x").has_value());
    CHECK_FALSE(parse("local:\\\\server\\share\\x").has_value());
  }
  // The host flag is injectable for portability.
  CHECK(parse("local:C:\\x", false) == std::nullopt);
  CHECK(parse("local:C:\\x", true) == std::optional<Parsed>(Parsed{"local", "C:\\x"}));
  CHECK(parse("local:\\\\server\\share\\x", true) ==
        std::optional<Parsed>(Parsed{"local", "\\\\server\\share\\x"}));
}

TEST_CASE(
    "rejects uppercase or invalid machine-like rooted prefixes in typed without breaking URLs, drives, or colon "
    "filenames",
    "[environment-path]") {
  const auto known = [](const std::string &) { return false; };
  for (const char *typo : {
           "GPU:/work/x",
           "GPU:~/notes",
           "GPU:C:\\Users\\x",
           "GPU:\\\\server\\share\\x",
           "LOCAL:/etc/passwd",
           "My_Box:/etc/passwd",
           "WRK_01JXYZ:/workspace",
           "wrk_:/x",
       }) {
    const auto result = typed(typo, known);
    INFO(typo);
    CHECK(isNotFound(result));
    if (!result.hasValue()) {
      CHECK(std::get<NotFound>(result.error()).machine == std::string(typo).substr(0, std::string(typo).find(':')));
    }
  }
  for (const char *allowed : {
           "HTTPS://host/x",
           "https://host/x",
           "skill://thing",
           "C:/Users/x",
           "C:\\Users\\x",
           "./GPU:/work/x",
           "relative/GPU:/work/x",
           "TO" "DO:notes.txt",
           "12:30/log.txt",
       }) {
    const auto result = typed(allowed, known);
    INFO(allowed);
    REQUIRE(result.hasValue());
    CHECK_FALSE(result.value().has_value());
  }
}

TEST_CASE("types a bare Windows drive as a plain path, and a drive-relative machine path as not absolute",
          "[environment-path]") {
  const auto known = [](const std::string &) { return true; };
  const auto plainDrive = typed("C:\\Users\\app", known);
  REQUIRE(plainDrive.hasValue());
  CHECK_FALSE(plainDrive.value().has_value());

  const auto machineDrive = typed("win:C:\\Users\\app", known);
  REQUIRE(machineDrive.hasValue());
  CHECK(machineDrive.value() == std::optional<Parsed>(Parsed{"win", "C:\\Users\\app"}));

  const auto driveRelative = typed("win:C:app", known);
  CHECK(isNotAbsolute(driveRelative));
  if (!driveRelative.hasValue()) {
    const auto &error = std::get<NotAbsolute>(driveRelative.error());
    CHECK(error.machine == "win");
    CHECK_FALSE(error.windows.has_value());
    CHECK(error.message() ==
          "Machine paths are absolute or start with ~/: write win:/… or win:~/… (for a local folder with that name, "
          "start with ./)");
  }
}

TEST_CASE("resolvePrefixed expands ~, checks Windows drive roots, and optionally refuses UNC/device shares",
          "[environment-path]") {
  const Rules posix(false);
  const Rules win(true);

  const auto expandedPosix = resolvePrefixed({
      .machine = "gpu",
      .written = "~/sub/../file.txt",
      .rules = posix,
      .text = std::nullopt,
      .home = [] { return homeAt("/home/worker"); },
      .origin = std::nullopt,
      .requireAbsolute = true,
      .rejectWindowsShare = false,
  });
  REQUIRE(expandedPosix.hasValue());
  CHECK(expandedPosix.value() == "/home/worker/file.txt");

  const auto expandedWin = resolvePrefixed({
      .machine = "win",
      .written = "~\\Docs\\a.txt",
      .rules = win,
      .text = std::nullopt,
      .home = [] { return homeAt("C:\\Users\\worker"); },
      .origin = std::nullopt,
      .requireAbsolute = true,
      .rejectWindowsShare = false,
  });
  REQUIRE(expandedWin.hasValue());
  CHECK(expandedWin.value() == "C:\\Users\\worker\\Docs\\a.txt");

  // POSIX does not expand backslash tilde; missing home refuses `~`.
  const auto posixBackslashTilde = resolvePrefixed({
      .machine = "gpu",
      .written = "~\\x",
      .rules = posix,
      .text = std::nullopt,
      .home = [] { return homeAt("/home/worker"); },
      .origin = std::nullopt,
      .requireAbsolute = true,
      .rejectWindowsShare = false,
  });
  CHECK(!posixBackslashTilde.hasValue());
  CHECK(std::holds_alternative<NotAbsolute>(posixBackslashTilde.error()));

  const auto missingHome = resolvePrefixed({
      .machine = "gpu",
      .written = "~/x",
      .rules = posix,
      .text = std::nullopt,
      .home = [] { return noHome(); },
      .origin = std::nullopt,
      .requireAbsolute = true,
      .rejectWindowsShare = false,
  });
  CHECK(!missingHome.hasValue());
  CHECK(std::holds_alternative<NotAbsolute>(missingHome.error()));
  CHECK(std::get<NotAbsolute>(missingHome.error()).windows == std::nullopt);

  // Windows UNC shares are allowed by default (for FileAccess) and refused when rejectWindowsShare is true (HTTP
  // routes).
  const auto allowedShare = resolvePrefixed({
      .machine = "win",
      .written = "\\\\server\\share\\a.png",
      .rules = win,
      .text = std::nullopt,
      .home = {},
      .origin = std::nullopt,
      .requireAbsolute = true,
      .rejectWindowsShare = false,
  });
  REQUIRE(allowedShare.hasValue());
  CHECK(allowedShare.value() == "\\\\server\\share\\a.png");

  const auto shareErr = resolvePrefixed({
      .machine = "win",
      .written = "\\\\server\\share\\a.png",
      .rules = win,
      .text = "win:\\\\server\\share\\a.png",
      .home = {},
      .origin = std::nullopt,
      .requireAbsolute = true,
      .rejectWindowsShare = true,
  });
  REQUIRE(!shareErr.hasValue());
  REQUIRE(std::holds_alternative<WindowsShareNotAllowed>(shareErr.error()));
  const auto &share = std::get<WindowsShareNotAllowed>(shareErr.error());
  CHECK(share.machine == "win");
  CHECK(share.text == "win:\\\\server\\share\\a.png");
  CHECK(share.message().find("Windows network shares and device paths are not read") != std::string::npos);

  // Bare Windows drives (`C:sub`) are always refused even when requireAbsolute is false.
  const auto driveRelativeErr = resolvePrefixed({
      .machine = "win",
      .written = "C:sub",
      .rules = win,
      .text = std::nullopt,
      .home = {},
      .origin = "D:\\work",
      .requireAbsolute = false,
      .rejectWindowsShare = false,
  });
  REQUIRE(!driveRelativeErr.hasValue());
  REQUIRE(std::holds_alternative<NotAbsolute>(driveRelativeErr.error()));
  CHECK(std::get<NotAbsolute>(driveRelativeErr.error()).windows == std::optional<bool>(true));

  // Relative and drive-root-relative paths resolve against origin when requireAbsolute is false.
  const auto rootedRelative = resolvePrefixed({
      .machine = "win",
      .written = "\\x",
      .rules = win,
      .text = std::nullopt,
      .home = {},
      .origin = "D:\\work",
      .requireAbsolute = false,
      .rejectWindowsShare = false,
  });
  REQUIRE(rootedRelative.hasValue());
  CHECK(rootedRelative.value() == "D:\\x");
}

TEST_CASE("environment path helpers format, normalize resources, and describe errors", "[environment-path]") {
  CHECK(format("gpu", "/work/a.txt") == "gpu:/work/a.txt");
  CHECK(isHomePath("~", Rules(false)));
  CHECK(isHomePath("~/a", Rules(false)));
  CHECK_FALSE(isHomePath("~\\a", Rules(false)));
  CHECK(isHomePath("~\\a", Rules(true)));
  CHECK_FALSE(isHomePath("gpu:~/a", Rules(false)));

  CHECK(resource("gpu", "/work/a.txt", Rules(false)) == "gpu:/work/a.txt");
  CHECK(resource("win", "C:\\Users\\a\\", Rules(true)) == "win:C:/Users/a/");
  CHECK(resource("win", "\\\\server\\share\\a.png", Rules(true)) == "win:\\\\server\\share\\a.png");

  const NotFound notFound{.machine = "ghost"};
  CHECK(notFound.message() == "No machine named \"ghost\".");

  const NotAbsolute posixError{.machine = "gpu", .windows = std::nullopt};
  CHECK(posixError.message() ==
        "Machine paths are absolute or start with ~/: write gpu:/… or gpu:~/… (for a local folder with that name, "
        "start with ./)");
  const NotAbsolute windowsError{.machine = "win", .windows = true};
  CHECK(windowsError.message() ==
        "Machine paths are absolute or start with ~/: write win:C:\\… or win:~/… (for a local folder with that name, "
        "start with ./)");

  const WindowsShareNotAllowed share{.machine = "win", .text = "win:\\\\server\\share\\a.png"};
  CHECK(share.message() ==
        "Windows network shares and device paths are not read on machines: \"win:\\\\\\\\server\\\\share\\\\a.png\". "
        "Write win:C:\\… or win:~/…");
}

TEST_CASE("environment path error codecs round-trip and validate tags", "[environment-path]") {
  const NotFound notFound{.machine = "ghost"};
  const Json notFoundJson = encodeValue(notFound);
  CHECK(notFoundJson == Json{{"_tag", "Machines.NotFound"}, {"machine", "ghost"}});
  CHECK(decode<NotFound>(notFoundJson).value() == notFound);
  CHECK_FALSE(decode<NotFound>(Json{{"_tag", "Machine.NotAbsolute"}, {"machine", "ghost"}}).hasValue());

  const NotAbsolute absent{.machine = "gpu", .windows = std::nullopt};
  const Json absentJson = encodeValue(absent);
  CHECK(absentJson == Json{{"_tag", "Machine.NotAbsolute"}, {"machine", "gpu"}});
  CHECK(decode<NotAbsolute>(absentJson).value() == absent);

  const NotAbsolute present{.machine = "win", .windows = true};
  const Json presentJson = encodeValue(present);
  CHECK(presentJson == Json{{"_tag", "Machine.NotAbsolute"}, {"machine", "win"}, {"windows", true}});
  CHECK(decode<NotAbsolute>(presentJson).value() == present);
  CHECK_FALSE(decode<NotAbsolute>(Json{{"_tag", "Machine.NotAbsolute"}, {"machine", "win"}, {"windows", nullptr}})
                .hasValue());
  CHECK_FALSE(decode<NotAbsolute>(Json{{"_tag", "Wrong"}, {"machine", "win"}}).hasValue());

  const WindowsShareNotAllowed share{.machine = "win", .text = "win:\\\\server\\share\\a.png"};
  const Json shareJson = encodeValue(share);
  CHECK(shareJson == Json{{"_tag", "Machine.WindowsShareNotAllowed"},
                          {"machine", "win"},
                          {"text", "win:\\\\server\\share\\a.png"}});
  CHECK(decode<WindowsShareNotAllowed>(shareJson).value() == share);
  CHECK_FALSE(decode<WindowsShareNotAllowed>(Json{{"_tag", "Machine.WindowsShareNotAllowed"}, {"machine", "win"}})
                .hasValue());
}
