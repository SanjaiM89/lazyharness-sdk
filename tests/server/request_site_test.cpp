#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>

#include "server/request_site.hpp"

namespace {

using lazycode::server::request_site::RequestSiteRequest;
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
