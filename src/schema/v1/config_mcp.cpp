#include "schema/v1/config_mcp.hpp"

namespace lazycode::schema::config_mcp_v1 {

namespace {

int64_t positiveInt(ObjectDecoder &fields, std::string_view key) {
  const int64_t value = fields.required<int64_t>(key);
  if (value <= 0) fields.fail(key, "expected a positive integer");
  return value;
}

}  // namespace

}  // namespace lazycode::schema::config_mcp_v1

namespace lazycode::schema {
namespace cmv1 = config_mcp_v1;

cmv1::OAuth Codec<cmv1::OAuth>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cmv1::OAuth out;
  out.clientId = fields.optional<std::string>("clientId");
  out.clientSecret = fields.optional<std::string>("clientSecret");
  out.scope = fields.optional<std::string>("scope");
  out.callbackPort = fields.optional<int64_t>("callbackPort");
  if (out.callbackPort && (*out.callbackPort < 1 || *out.callbackPort > 65535)) {
    fields.fail("callbackPort", "expected an integer between 1 and 65535");
  }
  out.redirectUri = fields.optional<std::string>("redirectUri");
  return out;
}

Json Codec<cmv1::OAuth>::encode(const cmv1::OAuth &value) {
  Json out = Json::object();
  put(out, "clientId", value.clientId);
  put(out, "clientSecret", value.clientSecret);
  put(out, "scope", value.scope);
  put(out, "callbackPort", value.callbackPort);
  put(out, "redirectUri", value.redirectUri);
  return out;
}

cmv1::OAuthOption Codec<cmv1::OAuthOption>::decode(const Json &value) {
  if (value.is_boolean()) {
    if (!value.get<bool>()) return cmv1::OAuthOption(false);
    detail::mismatch("false or an OAuth configuration", value);
  }
  return cmv1::OAuthOption(decodeValue<cmv1::OAuth>(value));
}

Json Codec<cmv1::OAuthOption>::encode(const cmv1::OAuthOption &value) {
  if (const auto *flag = std::get_if<bool>(&value)) return *flag;
  return encodeValue(std::get<cmv1::OAuth>(value));
}

cmv1::Local Codec<cmv1::Local>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "local") fields.fail("type", "expected local");
  cmv1::Local out;
  out.command = fields.required<std::vector<std::string>>("command");
  out.cwd = fields.optional<std::string>("cwd");
  out.environment = fields.optional<std::map<std::string, std::string>>("environment");
  out.enabled = fields.optional<bool>("enabled");
  out.codemode = fields.optional<bool>("codemode");
  if (fields.has("timeout")) out.timeout = cmv1::positiveInt(fields, "timeout");
  out.protocol = fields.optional<mcp::Protocol>("protocol");
  return out;
}

Json Codec<cmv1::Local>::encode(const cmv1::Local &value) {
  Json out = Json::object();
  out["type"] = "local";
  out["command"] = value.command;
  put(out, "cwd", value.cwd);
  put(out, "environment", value.environment);
  put(out, "enabled", value.enabled);
  put(out, "codemode", value.codemode);
  put(out, "timeout", value.timeout);
  put(out, "protocol", value.protocol);
  return out;
}

cmv1::Remote Codec<cmv1::Remote>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "remote") fields.fail("type", "expected remote");
  cmv1::Remote out;
  out.url = fields.required<std::string>("url");
  out.enabled = fields.optional<bool>("enabled");
  out.codemode = fields.optional<bool>("codemode");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.oauth = fields.optional<cmv1::OAuthOption>("oauth");
  if (fields.has("timeout")) out.timeout = cmv1::positiveInt(fields, "timeout");
  out.protocol = fields.optional<mcp::Protocol>("protocol");
  return out;
}

Json Codec<cmv1::Remote>::encode(const cmv1::Remote &value) {
  Json out = Json::object();
  out["type"] = "remote";
  out["url"] = value.url;
  put(out, "enabled", value.enabled);
  put(out, "codemode", value.codemode);
  put(out, "headers", value.headers);
  put(out, "oauth", value.oauth);
  put(out, "timeout", value.timeout);
  put(out, "protocol", value.protocol);
  return out;
}

cmv1::Info Codec<cmv1::Info>::decode(const Json &value) {
  if (!value.is_object()) detail::mismatch("an MCP server object", value);
  const auto found = value.find("type");
  if (found == value.end() || !found->is_string()) detail::mismatch("an MCP server type", value);
  const std::string type = found->get<std::string>();
  if (type == "local") return decodeValue<cmv1::Local>(value);
  if (type == "remote") return decodeValue<cmv1::Remote>(value);
  detail::mismatch("local or remote MCP server", value);
}

Json Codec<cmv1::Info>::encode(const cmv1::Info &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

}  // namespace lazycode::schema
