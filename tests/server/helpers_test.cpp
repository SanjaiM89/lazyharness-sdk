#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>

#include "server/content_headers.hpp"
#include "server/media_uri.hpp"
#include "server/pairing.hpp"
#include "server/range.hpp"

namespace {

using lazycode::server::byte_range::ByteRange;
using lazycode::server::byte_range::parse;
using lazycode::server::byte_range::Unsatisfiable;
namespace content_headers = lazycode::server::content_headers;

}  // namespace

TEST_CASE("parses single byte ranges and falls back on malformed headers", "[server][range]") {
  const auto none = parse(std::nullopt, 10);
  REQUIRE_FALSE(none.has_value());
  REQUIRE_FALSE(parse(std::string_view("bytes=-"), 10).has_value());
  REQUIRE_FALSE(parse(std::string_view("ops=0-1"), 10).has_value());
  REQUIRE_FALSE(parse(std::string_view("bytes=0-1,2-3"), 10).has_value());

  const auto explicitRange = parse(std::string_view("bytes=1-4"), 10);
  REQUIRE(explicitRange.has_value());
  REQUIRE(std::get<ByteRange>(*explicitRange) == ByteRange{1, 4});

  const auto openEnd = parse(std::string_view("bytes=5-"), 10);
  REQUIRE(openEnd.has_value());
  REQUIRE(std::get<ByteRange>(*openEnd) == ByteRange{5, 9});

  const auto suffix = parse(std::string_view("bytes=-3"), 10);
  REQUIRE(suffix.has_value());
  REQUIRE(std::get<ByteRange>(*suffix) == ByteRange{7, 9});

  const auto clamped = parse(std::string_view("bytes=2-999"), 10);
  REQUIRE(clamped.has_value());
  REQUIRE(std::get<ByteRange>(*clamped) == ByteRange{2, 9});

  REQUIRE(std::holds_alternative<Unsatisfiable>(*parse(std::string_view("bytes=-0"), 10)));
  REQUIRE(std::holds_alternative<Unsatisfiable>(*parse(std::string_view("bytes=10-"), 10)));
  REQUIRE(std::holds_alternative<Unsatisfiable>(*parse(std::string_view("bytes=3-2"), 10)));
  REQUIRE(std::holds_alternative<Unsatisfiable>(*parse(std::string_view("bytes=0-"), 0)));
}

TEST_CASE("download headers neutralize active content and encode dispositions", "[server][content-headers]") {
  const auto headers = content_headers::download(
      {.path = std::optional<std::string>("/tmp/dir/page.html"), .mime = "text/html"});
  REQUIRE(headers.at("content-type") == "text/plain; charset=utf-8");
  REQUIRE(headers.at("content-disposition") == "attachment; filename=\"page.html\"; filename*=UTF-8''page.html");
  REQUIRE(headers.at("content-security-policy") == std::string(content_headers::CONTENT_SECURITY_POLICY));
  REQUIRE(headers.at("referrer-policy") == "no-referrer");
  REQUIRE(headers.at("x-content-type-options") == "nosniff");

  const auto svg = content_headers::download(
      {.path = std::optional<std::string>("image.svg"), .mime = "image/svg+xml"});
  REQUIRE(svg.at("content-type") == "text/plain; charset=utf-8");
  REQUIRE(content_headers::download({.path = std::nullopt, .mime = "video/mp4"}).at("content-type") == "video/mp4");

  REQUIRE(content_headers::disposition("") == "attachment");
  REQUIRE(content_headers::disposition("a \"b\"\\c% d.txt") ==
          "attachment; filename=\"a _b__c_ d.txt\"; filename*=UTF-8''a%20%22b%22%5Cc%25%20d.txt");
  REQUIRE(content_headers::disposition("caf\u00e9 (1)*'.txt") ==
          "attachment; filename=\"caf_ (1)*'.txt\"; filename*=UTF-8''caf%C3%A9%20%281%29%2A%27.txt");
}

TEST_CASE("detects the media ref capabilities header", "[server][media-uri]") {
  REQUIRE_FALSE(lazycode::server::wantsMediaRefs({}));
  REQUIRE(lazycode::server::wantsMediaRefs({{"x-opencode-capabilities", "experimental-media-uri"}}));
  REQUIRE(lazycode::server::wantsMediaRefs(
      {{"x-opencode-capabilities", "other, Experimental-Media-URI ,more"}}));
  REQUIRE_FALSE(lazycode::server::wantsMediaRefs({{"x-opencode-capabilities", "experimental-media"}}));
}

TEST_CASE("issues single-use pairing codes", "[server][pairing]") {
  lazycode::server::pairing::ServerPairing pairing;
  const auto issued = pairing.issue();
  REQUIRE_FALSE(issued.code.empty());
  REQUIRE(issued.expires_in == 300);
  REQUIRE(pairing.consume(issued.code));
  REQUIRE_FALSE(pairing.consume(issued.code));
  REQUIRE_FALSE(pairing.consume("missing"));
  const auto second = pairing.issue();
  REQUIRE(second.code != issued.code);
}
