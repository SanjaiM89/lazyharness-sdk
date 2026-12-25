#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "server/etag.hpp"

using namespace lazycode::server::etag;

namespace {

std::vector<uint8_t> bytesOf(const std::string &text) { return std::vector<uint8_t>(text.begin(), text.end()); }

Response jsonResponse(const std::string &body = R"({"ok":true})") {
  Response response;
  response.status = 200;
  response.contentType = "application/json";
  response.body = Response::Body::buffered;
  response.bytes = bytesOf(body);
  return response;
}

Request request(const std::string &url, const std::string &method = "GET",
                std::optional<std::string> ifNoneMatch = std::nullopt) {
  return Request{method, url, std::move(ifNoneMatch)};
}

}  // namespace

TEST_CASE("emits weak ETag, Cache-Control, and Vary on allowlisted GET/HEAD JSON and returns 304 on weak match",
          "[server][etag]") {
  const std::string payload = R"({"data":[{"id":"m1"}]})";
  const auto first = apply(request("/api/model"), jsonResponse(payload));
  REQUIRE(first.has_value());
  CHECK_FALSE(first->notModified);
  const std::string tag = first->etag;
  REQUIRE(tag.starts_with("W/\""));
  REQUIRE(tag.ends_with("\""));
  for (std::size_t index = 3; index + 1 < tag.size(); ++index) {
    const char character = tag[index];
    const bool allowed = (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
                         (character >= '0' && character <= '9') || character == '-' || character == '_';
    CHECK(allowed);
  }
  CHECK(first->cacheControl == "no-cache");
  CHECK(first->vary == "Accept-Encoding, Authorization, X-OpenCode-Directory");

  const std::string strong = tag.substr(2);
  for (const std::string &ifNoneMatch : {tag, strong, std::string("*"), "\"other\", " + tag, "w/" + strong}) {
    const auto hit = apply(request("/api/model", "GET", ifNoneMatch), jsonResponse(payload));
    REQUIRE(hit.has_value());
    CHECK(hit->notModified);
    CHECK(hit->etag == tag);
    CHECK(hit->cacheControl == "no-cache");
    CHECK(hit->vary == "Accept-Encoding, Authorization, X-OpenCode-Directory");
  }

  const auto headHit = apply(request("/api/model", "HEAD", tag), jsonResponse(payload));
  REQUIRE(headHit.has_value());
  CHECK(headHit->notModified);

  const auto withCommaTag = apply(request("/api/model", "GET", "\"a,*,b\", " + tag), jsonResponse(payload));
  REQUIRE(withCommaTag.has_value());
  CHECK(withCommaTag->notModified);

  for (const std::string &nonMatch : {
           std::string("W/\"different\""),
           std::string("W/\"a,*,b\""),
           std::string("\"foo, bar\""),
           std::string("\"unclosed, *"),
           tag + ", \"unclosed",
           std::string("\"other\", *"),
           std::string("\"a\" \"b\""),
       }) {
    const auto miss = apply(request("/api/model", "GET", nonMatch), jsonResponse(payload));
    REQUIRE(miss.has_value());
    CHECK_FALSE(miss->notModified);
    CHECK(miss->etag == tag);
  }
}

TEST_CASE("merges existing Vary tokens without duplicates and preserves wildcard Vary", "[server][etag]") {
  auto response = jsonResponse();
  response.vary = "Origin, accept-encoding";
  const auto merged = apply(request("/api/config"), response);
  REQUIRE(merged.has_value());
  CHECK(merged->vary == "Origin, accept-encoding, Authorization, X-OpenCode-Directory");

  auto wildcardResponse = jsonResponse();
  wildcardResponse.vary = "Origin, *";
  const auto wildcard = apply(request("/api/config"), wildcardResponse);
  REQUIRE(wildcard.has_value());
  CHECK(wildcard->vary == "*");
}

TEST_CASE("skips mutations, unallowlisted paths, existing ETag, no-store, streams, encoded, and >2 MiB bodies",
          "[server][etag]") {
  CHECK_FALSE(apply(request("/api/config", "POST"), jsonResponse()).has_value());
  CHECK_FALSE(apply(request("/api/config/secret"), jsonResponse()).has_value());
  CHECK_FALSE(apply(request("/api/config;anything"), jsonResponse()).has_value());
  CHECK_FALSE(apply(request("/api/config;v=1?x=1"), jsonResponse()).has_value());
  CHECK_FALSE(apply(request("/api/event"), jsonResponse()).has_value());

  auto notFound = jsonResponse();
  notFound.status = 404;
  CHECK_FALSE(apply(request("/api/config"), notFound).has_value());

  auto noStore = jsonResponse();
  noStore.cacheControl = "private, no-store";
  CHECK_FALSE(apply(request("/api/config"), noStore).has_value());

  auto encoded = jsonResponse();
  encoded.contentEncoding = "gzip";
  CHECK_FALSE(apply(request("/api/config"), encoded).has_value());

  auto plain = jsonResponse();
  plain.contentType = "text/plain";
  CHECK_FALSE(apply(request("/api/config"), plain).has_value());

  auto streaming = jsonResponse();
  streaming.body = Response::Body::streaming;
  streaming.bytes = {};
  CHECK_FALSE(apply(request("/api/config"), streaming).has_value());

  auto empty = jsonResponse();
  empty.body = Response::Body::empty;
  empty.bytes = {};
  CHECK_FALSE(apply(request("/api/config"), empty).has_value());

  auto huge = jsonResponse();
  huge.bytes = std::vector<uint8_t>(2 * 1024 * 1024 + 1, 0x20);
  CHECK_FALSE(apply(request("/api/config"), huge).has_value());

  auto declaredHuge = jsonResponse();
  declaredHuge.contentLength = 2 * 1024 * 1024 + 1;
  CHECK_FALSE(apply(request("/api/config"), declaredHuge).has_value());

  auto existing = jsonResponse();
  existing.etag = "\"keep-me\"";
  CHECK_FALSE(apply(request("/api/config"), existing).has_value());
}

TEST_CASE("etag helpers normalize paths, JSON media types, weak validators and vary tokens", "[server][etag]") {
  CHECK(requestPathname("/api/model") == "/api/model");
  CHECK(requestPathname("/api/model?x=1#fragment") == "/api/model");
  CHECK(requestPathname("http://localhost:4096/api/config?x=1") == "/api/config");
  CHECK(requestPathname("https://host/api/location#top") == "/api/location");
  CHECK(requestPathname("not a url/path") == "not a url/path");

  CHECK(isJsonContentType("application/json"));
  CHECK(isJsonContentType("  Application/JSON ; charset=utf-8"));
  CHECK(isJsonContentType("application/problem+json"));
  CHECK(isJsonContentType("application/vnd.api+json;version=2"));
  CHECK_FALSE(isJsonContentType(std::nullopt));
  CHECK_FALSE(isJsonContentType("text/plain"));
  CHECK_FALSE(isJsonContentType("application/jsonx"));

  CHECK(stripWeak("W/\"abc\"") == "\"abc\"");
  CHECK(stripWeak("  w/\"abc\"  ") == "\"abc\"");
  CHECK(stripWeak("\"abc\"") == "\"abc\"");

  CHECK(mergeVary(std::nullopt) == "Accept-Encoding, Authorization, X-OpenCode-Directory");
  CHECK(mergeVary(std::string("  ")) == "Accept-Encoding, Authorization, X-OpenCode-Directory");
  CHECK(mergeVary(std::string("*, Origin")) == "*");
  CHECK(mergeVary(std::string("Origin, , X-OpenCode-Directory")) ==
        "Origin, X-OpenCode-Directory, Accept-Encoding, Authorization");

  const auto ok = bytesOf(R"({"ok":true})");
  CHECK(etagFor(ok) == "W/\"QGLtr3UPuAdOfoPgyQKMlOMkaKi28WFHdDKO8EUVD5M\"");
  CHECK(etagFor({}) == "W/\"47DEQpj8HBSa-_TImW-5JCeuQeRkm5NMpJWZG3hSuFU\"");

  // A matching validator only under a cacheable path is reported as notModified by apply.
  auto noStore = jsonResponse();
  noStore.cacheControl = "NO-STORE";
  CHECK_FALSE(apply(request("/api/model"), noStore).has_value());
  auto privateNoStore = jsonResponse();
  privateNoStore.cacheControl = "public; no-store; max-age=0";
  CHECK_FALSE(apply(request("/api/model"), privateNoStore).has_value());
  auto forStore = jsonResponse();
  forStore.cacheControl = "no-storex";
  CHECK(apply(request("/api/model"), forStore).has_value());
}
