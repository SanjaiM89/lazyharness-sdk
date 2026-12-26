#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>

#include "server/request_site.hpp"

namespace {

using lazycode::server::request_site::RequestSiteRequest;
using lazycode::server::request_site::middleware;
using lazycode::server::request_site::rejected;

const std::map<std::string, std::string> kCrossSiteNav = {
    {"sec-fetch-site", "cross-site"},
    {"sec-fetch-mode", "navigate"},
    {"sec-fetch-dest", "document"},
};

bool check(const std::string &url, const std::map<std::string, std::string> &headers = kCrossSiteNav) {
  return rejected(RequestSiteRequest{url, headers});
}

}  // namespace

TEST_CASE(
    "RequestSite rejects duplicate slashes, case/percent-encoding variants, and traversal into artifact views without throwing",
    "[server][request-site]") {
  REQUIRE(check("//api/experimental/machine/file/read"));
  REQUIRE(check("///api//path"));
  REQUIRE(check("/API/path"));
  REQUIRE(check("/%61pi/path"));
  REQUIRE(check("/api;foo=1"));
  REQUIRE(check("/api/fs/read/../../../api/experimental/artifacts/art_1/view/"));
  REQUIRE_FALSE(check("//a:b/api/info"));
  REQUIRE_FALSE(check("/api/experimental/artifacts/art_1/view/"));
}

TEST_CASE("RequestSite middleware returns the 403 JSON rejection only for rejected requests",
          "[server][request-site]") {
  const RequestSiteRequest blocked{"/api/fs/read/page.html", kCrossSiteNav};
  const auto response = middleware(blocked);
  REQUIRE(response.has_value());
  CHECK(response->status == 403);
  CHECK(response->body == lazycode::schema::Json{{"_tag", "ForbiddenError"},
                                      {"message", "Cross-site requests to the API are not allowed"}});

  const std::map<std::string, std::string> sameOriginNav = {
      {"sec-fetch-site", "same-origin"},
      {"sec-fetch-mode", "navigate"},
      {"sec-fetch-dest", "document"},
  };
  CHECK_FALSE(middleware(RequestSiteRequest{"/api/fs/read/page.html", sameOriginNav}).has_value());
  CHECK_FALSE(middleware(RequestSiteRequest{"/api/fs/read/page.html", {}}).has_value());
  const std::map<std::string, std::string> allowedCors = {
      {"sec-fetch-site", "cross-site"},
      {"sec-fetch-mode", "cors"},
      {"origin", "http://localhost:3000"},
  };
  CHECK_FALSE(middleware(RequestSiteRequest{"/api/fs/read/page.html", allowedCors}).has_value());
}
