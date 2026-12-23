#include "protocol/groups/server.hpp"

#include <string>
#include <vector>

namespace lazycode::protocol::groups {

bool isPairingConnectURL(std::string_view pathname) {
  if (!pathname.starts_with("/auth/connect/")) return false;
  const std::string_view code = pathname.substr(14);
  return !code.empty() && code.find('/') == std::string_view::npos;
}

Group makeServerGroup() {
  Group group{"server.server", "server", "", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/info",
      .operationId = "server.info",
      .summary = "Get server info",
      .description = "Return the server identity, connection URLs, paths, and readiness status.",
      .tags = {"server"},
      .success = "ServerInfo",
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/pair",
      .operationId = "server.pair",
      .summary = "Create pairing code",
      .description = "Create a short-lived, single-use code for a /auth/connect/:code pairing link.",
      .tags = {"server"},
      .success = "PairingCode",
      .errors = {"ForbiddenError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = std::string(PAIRING_CONNECT_PATH),
      .operationId = "server.connect",
      .summary = "Redeem pairing code",
      .description = "Redeem a pairing code. Browsers receive a session cookie and a redirect to the web "
                     "app; requests that accept JSON receive a session token to use as the password.",
      .tags = {"server"},
      .params = {{"code", "string"}},
      .success = "PairingSession",
      .errors = {"UnauthorizedError", "ForbiddenError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::PairingCode;
using lazycode::protocol::groups::PairingSession;
using lazycode::protocol::groups::ServerInfo;
using lazycode::protocol::groups::ServerInfoCapabilities;

ServerInfo Codec<ServerInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ServerInfo out;
  out.version = fields.required<std::string>("version");
  out.pid = fields.required<int>("pid");
  if (out.pid < 0) fields.fail("pid", "expected a non-negative integer");
  out.hostname = fields.optional<std::string>("hostname");
  out.urls = fields.required<std::vector<std::string>>("urls");
  if (!fields.has("paths")) fields.fail("paths", "missing required property");
  ObjectDecoder paths(value.at("paths"));
  out.paths.tmp = paths.required<std::string>("tmp");
  if (fields.has("capabilities") && !value.at("capabilities").is_null()) {
    ObjectDecoder capabilities(value.at("capabilities"));
    ServerInfoCapabilities decoded;
    decoded.persistentPty = capabilities.optional<bool>("persistentPty");
    out.capabilities = decoded;
  }
  return out;
}

Json Codec<ServerInfo>::encode(const ServerInfo &value) {
  Json out = Json::object();
  out["version"] = value.version;
  out["pid"] = value.pid;
  put(out, "hostname", value.hostname);
  out["urls"] = value.urls;
  out["paths"] = Json{{"tmp", value.paths.tmp}};
  if (value.capabilities) {
    Json capabilities = Json::object();
    put(capabilities, "persistentPty", value.capabilities->persistentPty);
    out["capabilities"] = std::move(capabilities);
  }
  return out;
}

PairingCode Codec<PairingCode>::decode(const Json &value) {
  ObjectDecoder fields(value);
  PairingCode out;
  out.code = fields.required<std::string>("code");
  out.expiresIn = fields.required<int>("expires_in");
  return out;
}

Json Codec<PairingCode>::encode(const PairingCode &value) {
  return Json{{"code", value.code}, {"expires_in", value.expiresIn}};
}

PairingSession Codec<PairingSession>::decode(const Json &value) {
  ObjectDecoder fields(value);
  PairingSession out;
  out.token = fields.required<std::string>("token");
  return out;
}

Json Codec<PairingSession>::encode(const PairingSession &value) { return Json{{"token", value.token}}; }

}  // namespace lazycode::schema
