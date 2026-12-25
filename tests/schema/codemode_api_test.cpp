#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/codemode_api.hpp"

using namespace lazycode::schema::codemode_api;

namespace {

std::string okPath(const std::string &raw) {
  const auto result = path(raw);
  REQUIRE(result.hasValue());
  return result.value();
}

std::string errorMessage(const std::string &raw) {
  const auto result = path(raw);
  REQUIRE(!result.hasValue());
  CHECK(result.error() == InvalidUri{raw});
  return result.error().message();
}

}  // namespace

TEST_CASE("CodeModeApi path accepts only opencode:///api URLs and preserves query text", "[codemode-api]") {
  CHECK(okPath("opencode:///api/session") == "/api/session");
  CHECK(okPath("opencode:///api/session?limit=1") == "/api/session?limit=1");
  CHECK(okPath("opencode:///api/vcs/status?location[directory]=/query/dir") ==
        "/api/vcs/status?location[directory]=/query/dir");
  CHECK(okPath("opencode:///api/experimental/session/ses_1/context/usage?includeText=true") ==
        "/api/experimental/session/ses_1/context/usage?includeText=true");
  CHECK(okPath("opencode:///api/session#fragment") == "/api/session");
  CHECK(okPath("opencode:///api/session?") == "/api/session");
  CHECK(okPath("opencode:///api/session?q=a#frag") == "/api/session?q=a");
  CHECK(okPath("opencode:///api/") == "/api/");
  CHECK(okPath("opencode:///api/x?q=a+b&r=%20") == "/api/x?q=a+b&r=%20");
}

TEST_CASE("CodeModeApi path normalizes URL path segments and percent-encoding", "[codemode-api]") {
  CHECK(okPath("opencode:///api/a/../b") == "/api/b");
  CHECK(okPath("opencode:///api/a//b/./c/../d") == "/api/a//b/d");
  CHECK(okPath("opencode:///api/.") == "/api/");
  CHECK(okPath("opencode:///api/a/.") == "/api/a/");
  CHECK(okPath("opencode:///api/a/..") == "/api/");
  CHECK(okPath("opencode:///api/x%20y") == "/api/x%20y");
  CHECK(okPath("opencode:///api/x y") == "/api/x%20y");
  CHECK(okPath("opencode:///api/x\"y?q=\"<>'`{}[]/|^é") ==
        "/api/x%22y?q=%22%3C%3E'`{}[]/|^%C3%A9");
  CHECK(okPath("opencode:///api/x\ty?q=a\tb") == "/api/xy?q=ab");
  CHECK(okPath("opencode:///api/a\\b") == "/api/a\\b");
  CHECK(okPath("opencode:///api/x?q=a b") == "/api/x?q=a%20b");
}

TEST_CASE("CodeModeApi path rejects non-API URLs with the upstream message", "[codemode-api]") {
  const std::string expected =
      "Invalid opencode URI \"<raw>\": use opencode:///api/..., for example \"opencode:///api/session\".";
  auto expectedFor = [&](const std::string &raw) {
    std::string text = expected;
    const size_t at = text.find("<raw>");
    return text.replace(at, 5, raw);
  };

  CHECK(errorMessage("opencode://api/session") == expectedFor("opencode://api/session"));
  CHECK(errorMessage("opencode:x@evil.com/api/info") == expectedFor("opencode:x@evil.com/api/info"));
  CHECK(errorMessage("opencode:///openapi.json") == expectedFor("opencode:///openapi.json"));
  CHECK(errorMessage("opencode:///api") == expectedFor("opencode:///api"));
  CHECK(errorMessage("opencode:///API/x") == expectedFor("opencode:///API/x"));
  CHECK(errorMessage("opencode:///api/../x") == expectedFor("opencode:///api/../x"));
  CHECK(errorMessage("opencode:///api/..") == expectedFor("opencode:///api/.."));
  CHECK(errorMessage("not a url") == expectedFor("not a url"));

  CHECK(unavailableMessage() == "opencode:// URLs are unavailable in this environment.");
  CHECK(disabledMessage() ==
        "opencode:// URLs are off. In a local or dev build, enable them with OPENCODE_FLAGS=opencode_api or "
        "\"experimental\": { \"opencode_api\": true }.");
}
