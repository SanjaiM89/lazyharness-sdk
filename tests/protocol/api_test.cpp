#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "protocol/api.hpp"
#include "protocol/api_registry.hpp"
#include "protocol/groups/experimental/browser_tunnel.hpp"
#include "protocol/groups/flag.hpp"
#include "protocol/groups/location.hpp"
#include "protocol/groups/machine.hpp"
#include "protocol/groups/media.hpp"
#include "protocol/groups/usage.hpp"

using namespace lazycode::protocol;
using namespace lazycode::protocol::groups;
using lazycode::schema::decode;
using lazycode::schema::encode;

TEST_CASE("the API document lists every registered operation", "[protocol-api]") {
  Api api;
  api.add(makeLocationGroup());
  api.add(makeFlagGroup());
  api.add(makeUsageGroup());

  const lazycode::schema::Json document = api.toOpenApi();
  const auto &paths = document.at("paths");
  REQUIRE(paths.contains("/api/location"));
  REQUIRE(paths.at("/api/location").at("get").at("operationId") == "location.get");
  REQUIRE(paths.at("/api/location/reload").at("post").at("operationId") == "location.reload");
  REQUIRE(paths.at("/api/experimental/flag").at("get").at("operationId") == "experimental.flag.get");
  REQUIRE(paths.at("/api/experimental/usage/limits").at("get").at("operationId") == "experimental.usage.limits");
  REQUIRE(paths.at("/api/experimental/flag").at("get").at("tags") == lazycode::schema::Json::array({"flag"}));
  REQUIRE(paths.at("/api/location").at("get").at("parameters").at(0).at("style") == "deepObject");
  REQUIRE(paths.at("/api/location").at("get").at("responses").contains("200"));
  REQUIRE(paths.at("/api/location/reload").at("post").at("responses").contains("204"));
  REQUIRE(paths.at("/api/location/reload").at("post").at("responses").contains("503"));
}

TEST_CASE("path parameters are templated in the document", "[protocol-api]") {
  REQUIRE(openApiPath("/api/rpc/:rpcID/:method") == "/api/rpc/{rpcID}/{method}");
  REQUIRE(openApiPath("/api/location") == "/api/location");

  Api api;
  Group experimental{"server.experimental", "experimental", "", {}};
  experimental.routes.push_back(mediaGetEndpoint());
  api.add(std::move(experimental));
  const lazycode::schema::Json document = api.toOpenApi();
  const auto &paths = document.at("paths");
  REQUIRE(paths.contains("/api/experimental/media/{hash}"));
  const auto &operation = paths.at("/api/experimental/media/{hash}").at("get");
  REQUIRE(operation.at("parameters").at(0).at("in") == "path");
  REQUIRE(operation.at("parameters").at(0).at("required") == true);
  REQUIRE(operation.at("responses").at("200").at("content").contains("application/octet-stream"));
  REQUIRE(operation.at("responses").contains("404"));

  REQUIRE(isMediaHash(std::string(64, 'a')));
  REQUIRE(!isMediaHash(std::string(63, 'a')));
  REQUIRE(!isMediaHash(std::string(64, 'A')));
}

TEST_CASE("websocket upgrade requests are detected", "[protocol-api]") {
  REQUIRE(isWebSocketUpgrade("GET", {{"upgrade", "WebSocket"}, {"connection", "keep-alive, Upgrade"}}));
  REQUIRE(!isWebSocketUpgrade("POST", {{"upgrade", "websocket"}, {"connection", "upgrade"}}));
  REQUIRE(!isWebSocketUpgrade("GET", {{"upgrade", "websocket"}, {"connection", "keep-alive"}}));

  REQUIRE(isMachineLinkUpgrade("GET", "/api/experimental/machine/link?x=1",
                               {{"upgrade", "websocket"}, {"connection", "upgrade"}}));
  REQUIRE(!isMachineLinkUpgrade("GET", "/api/other", {{"upgrade", "websocket"}, {"connection", "upgrade"}}));

  const Headers tunnelHeaders{
      {"upgrade", "websocket"}, {"connection", "upgrade"}, {"x-opencode-browser-ticket", "ticket"}};
  REQUIRE(hasBrowserTunnelUpgrade("GET", "/api/experimental/browser/tunnel?x=1", tunnelHeaders));
  REQUIRE(!hasBrowserTunnelUpgrade("GET", "/api/experimental/browser/tunnel",
                                  {{"upgrade", "websocket"}, {"connection", "upgrade"}, {"x-opencode-browser-ticket", "  "}}));
}

TEST_CASE("location queries parse the deep-object form", "[protocol-api]") {
  REQUIRE(locationQueryFrom({}) == LocationQuery{});
  const LocationQuery query = locationQueryFrom({{"location[directory]", "/tmp/x"}});
  REQUIRE(query.location);
  REQUIRE(query.location->directory == "/tmp/x");

  const LocationQuery decoded = decode<LocationQuery>(encode<LocationQuery>(query)).value();
  REQUIRE(decoded == query);
  REQUIRE(decode<LocationQuery>(lazycode::schema::Json{{"location", nullptr}}).value() == LocationQuery{});
}

TEST_CASE("the API serves every upstream operation", "[protocol-api]") {
  std::ifstream file(std::string(TEST_DATA_DIR) + "/protocol/openapi.json");
  REQUIRE(file.good());
  const lazycode::schema::Json spec = lazycode::schema::Json::parse(file);

  const auto operationsOf = [](const lazycode::schema::Json &document) {
    std::set<std::string> operations;
    for (const auto &[path, item] : document.at("paths").items()) {
      for (const auto &[method, operation] : item.items()) {
        if (method != "get" && method != "post" && method != "put" && method != "patch" && method != "delete" &&
            method != "head" && method != "options")
          continue;
        std::string upper = method;
        std::transform(upper.begin(), upper.end(), upper.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        operations.insert(upper + " " + path);
      }
    }
    return operations;
  };

  const std::set<std::string> expected = operationsOf(spec);
  const std::set<std::string> served = operationsOf(makeDefaultApi().toOpenApi());
  std::vector<std::string> missing;
  for (const std::string &operation : expected) {
    if (!served.contains(operation)) missing.push_back(operation);
  }
  for (const std::string &operation : missing) WARN("missing: " + operation);
  REQUIRE(missing.empty());
}

TEST_CASE("routes under /api/experimental, and only those, have experimental.* identifiers", "[protocol-api]") {
  const Api api = makeDefaultApi();
  std::vector<std::string> offenders;
  size_t operations = 0;
  for (const Route &route : api.routes()) {
    operations++;
    const bool experimentalPath = route.path == "/api/experimental" || route.path.starts_with("/api/experimental/");
    const bool experimentalId = route.operationId.starts_with("experimental.");
    if (experimentalPath != experimentalId) offenders.push_back(route.operationId + " " + route.path);
  }
  REQUIRE(operations > 100);
  for (const std::string &offender : offenders) WARN(offender);
  REQUIRE(offenders.empty());
}
