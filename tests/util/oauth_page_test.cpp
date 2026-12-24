#include <catch2/catch_test_macros.hpp>

#include <string>

#include "util/oauth_page.hpp"

namespace {

size_t count(const std::string &text, const std::string &needle) {
  size_t found = 0;
  size_t position = 0;
  while ((position = text.find(needle, position)) != std::string::npos) {
    ++found;
    position += needle.size();
  }
  return found;
}

}  // namespace

TEST_CASE("renders a neutral page when sign-in is cancelled", "[oauth-page]") {
  lazycode::util::oauth_page::CallbackPageOptions options;
  options.provider = "Poe";
  const std::string html = lazycode::util::oauth_page::cancelled(options);
  REQUIRE(html.find("Authorization cancelled") != std::string::npos);
  REQUIRE(html.find("You didn't connect OpenCode to Poe.") != std::string::npos);
  REQUIRE(html.find("data-status=\"cancelled\"") != std::string::npos);
  REQUIRE(html.find("Authorization failed") == std::string::npos);
  REQUIRE(html.find("<script>") == std::string::npos);
}

TEST_CASE("escapes bootstrap options embedded in the inline script", "[oauth-page]") {
  lazycode::util::oauth_page::BootstrapOptions options;
  options.provider = "xAI</script><script>alert(\"provider\")</script>";
  options.tokenPath = "/token</script><script>alert(\"path\")</script>";
  const std::string html = lazycode::util::oauth_page::bootstrap(options);
  REQUIRE(count(html, "</script>") == 1);
  REQUIRE(html.find("xAI\\u003c/script>\\u003cscript>alert(\\\"provider\\\")\\u003c/script>") != std::string::npos);
  REQUIRE(html.find("/token\\u003c/script>\\u003cscript>alert(\\\"path\\\")\\u003c/script>") != std::string::npos);
}
