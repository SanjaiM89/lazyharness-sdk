#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/oauth_redirect.hpp"

using namespace lazycode::ai::oauth_redirect;
using RouteURL = lazycode::ai::route::endpoint::URL;

TEST_CASE("parses a pasted redirect code with trimmed URL and search params") {
  const auto result = pasted("  https://client.example/callback?state=abc%20def&code=the+code&extra=1\n", "abc def");
  REQUIRE(result.hasValue());
  const auto &value = result.value();
  REQUIRE(value.url.has_value());
  CHECK(value.url->toString() == "https://client.example/callback?state=abc+def&code=the+code&extra=1");
  CHECK(value.code == std::optional<std::string>("the code"));
  CHECK_FALSE(value.error.has_value());
  CHECK(value.params == Params{{"state", "abc def"}, {"code", "the code"}, {"extra", "1"}});
}

TEST_CASE("uses first state and code query values like URLSearchParams.get") {
  const auto result = pasted(
      "https://client.example/callback?state=expected&state=other&code=first&code=second", "expected");
  REQUIRE(result.hasValue());
  CHECK(result.value().code == std::optional<std::string>("first"));
  CHECK(result.value().url.has_value());
  CHECK(result.value().url->searchParams().size() == 4);
}

TEST_CASE("returns provider errors from a valid redirect without requiring a code") {
  const auto described = pasted(
      "https://client.example/callback?state=s&error=access_denied&error_description=User%20declined", "s");
  REQUIRE(described.hasValue());
  CHECK(described.value().error == std::optional<std::string>("User declined"));
  CHECK_FALSE(described.value().url.has_value());
  CHECK_FALSE(described.value().code.has_value());
  CHECK(described.value().params.size() == 3);

  const auto plain = pasted("https://client.example/callback?state=s&error=server_error", "s");
  REQUIRE(plain.hasValue());
  CHECK(plain.value().error == std::optional<std::string>("server_error"));
  CHECK_FALSE(plain.value().code.has_value());

  const auto fallback = pasted(
      "https://client.example/callback?state=s&error=access_denied&error_description=", "s");
  REQUIRE(fallback.hasValue());
  CHECK(fallback.value().error == std::optional<std::string>("access_denied"));

  const auto withCode = pasted(
      "https://client.example/callback?state=s&code=ignored&error=access_denied", "s");
  REQUIRE(withCode.hasValue());
  CHECK(withCode.value().error == std::optional<std::string>("access_denied"));
  CHECK_FALSE(withCode.value().code.has_value());
  CHECK_FALSE(withCode.value().url.has_value());
}

TEST_CASE("rejects invalid, mismatched and codeless pasted redirects") {
  const auto invalid = pasted("pasted", "s");
  REQUIRE_FALSE(invalid.hasValue());
  CHECK(invalid.error() == "Paste the full URL from the browser's address bar");

  const auto noAuthority = pasted("https://", "s");
  REQUIRE_FALSE(noAuthority.hasValue());
  CHECK(noAuthority.error() == "Paste the full URL from the browser's address bar");

  const auto mismatch = pasted("https://client.example/callback?state=other&code=c", "s");
  REQUIRE_FALSE(mismatch.hasValue());
  CHECK(mismatch.error() == "This URL belongs to a different sign-in");

  const auto missingState = pasted("https://client.example/callback?code=c", "s");
  REQUIRE_FALSE(missingState.hasValue());
  CHECK(missingState.error() == "This URL belongs to a different sign-in");

  const auto missingCode = pasted("https://client.example/callback?state=s", "s");
  REQUIRE_FALSE(missingCode.hasValue());
  CHECK(missingCode.error() == "The URL does not contain an authorization code");

  const auto emptyCode = pasted("https://client.example/callback?state=s&code=", "s");
  REQUIRE_FALSE(emptyCode.hasValue());
  CHECK(emptyCode.error() == "The URL does not contain an authorization code");
}

TEST_CASE("submits through received or failed callbacks and keeps waiting on paste failures") {
  std::optional<std::string> receivedCode;
  std::optional<std::string> receivedState;
  bool received = false;
  std::optional<std::string> failedMessage;

  Submission submission{
      .state = "s",
      .received =
          [&](const std::string &code, const Params &params, const RouteURL &url) {
            received = true;
            receivedCode = code;
            for (const auto &[name, value] : params) {
              if (name == "state") receivedState = value;
            }
            CHECK(url.toString().starts_with("https://client.example/callback?"));
          },
      .failed = [&](const std::string &message) { failedMessage = message; },
  };

  const auto ok = submit(submission, " https://client.example/callback?state=s&code=abc ");
  REQUIRE(ok.hasValue());
  CHECK(received);
  CHECK(receivedCode == std::optional<std::string>("abc"));
  CHECK(receivedState == std::optional<std::string>("s"));
  CHECK_FALSE(failedMessage.has_value());

  received = false;
  receivedCode.reset();
  const auto providerError =
      submit(submission, "https://client.example/callback?state=s&error=access_denied");
  REQUIRE(providerError.hasValue());
  CHECK_FALSE(received);
  CHECK(failedMessage == std::optional<std::string>("access_denied"));

  failedMessage.reset();
  const auto wrongState = submit(submission, "https://client.example/callback?state=other&code=abc");
  REQUIRE_FALSE(wrongState.hasValue());
  CHECK(wrongState.error() == "This URL belongs to a different sign-in");
  CHECK_FALSE(received);
  CHECK_FALSE(failedMessage.has_value());

  const auto incomplete = submit(Submission{.state = "s"}, "https://client.example/callback?state=s&code=abc");
  REQUIRE_FALSE(incomplete.hasValue());
  CHECK(incomplete.error() == "submission callbacks are required");
}
