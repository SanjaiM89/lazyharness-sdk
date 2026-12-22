#include "schema/mcp.hpp"

namespace lazycode::schema::mcp {

std::string_view toString(Protocol value) {
  switch (value) {
    case Protocol::legacy: return "legacy";
    case Protocol::auto_: return "auto";
    case Protocol::revision20260728: return "2026-07-28";
  }
  return "auto";
}

std::string_view toString(StatusKind value) {
  switch (value) {
    case StatusKind::connected: return "connected";
    case StatusKind::pending: return "pending";
    case StatusKind::disabled: return "disabled";
    case StatusKind::failed: return "failed";
    case StatusKind::needsAuth: return "needs_auth";
  }
  return "pending";
}

std::string_view toString(SubscriptionStatusKind value) {
  switch (value) {
    case SubscriptionStatusKind::pending: return "pending";
    case SubscriptionStatusKind::active: return "active";
    case SubscriptionStatusKind::endedUnavailable: return "unavailable";
    case SubscriptionStatusKind::endedTerminated: return "terminated";
    case SubscriptionStatusKind::endedRejected: return "rejected";
  }
  return "pending";
}

}  // namespace lazycode::schema::mcp

namespace lazycode::schema {
namespace mcp_ns = mcp;

namespace {

void requirePositive(ObjectDecoder &fields, std::optional<int64_t> &value, std::string_view key) {
  if (value && *value <= 0) fields.fail(key, "expected a positive integer");
}

std::optional<Json> optionalJson(ObjectDecoder &fields, std::string_view key) {
  if (!fields.has(key)) return std::nullopt;
  return Codec<Json>::decode(fields.value().at(std::string(key)));
}

}  // namespace

mcp_ns::TimeoutConfig Codec<mcp_ns::TimeoutConfig>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::TimeoutConfig out;
  out.startup = fields.optional<int64_t>("startup");
  requirePositive(fields, out.startup, "startup");
  out.catalog = fields.optional<int64_t>("catalog");
  requirePositive(fields, out.catalog, "catalog");
  out.execution = fields.optional<int64_t>("execution");
  requirePositive(fields, out.execution, "execution");
  return out;
}

Json Codec<mcp_ns::TimeoutConfig>::encode(const mcp_ns::TimeoutConfig &value) {
  Json out = Json::object();
  put(out, "startup", value.startup);
  put(out, "catalog", value.catalog);
  put(out, "execution", value.execution);
  return out;
}

mcp_ns::Protocol Codec<mcp_ns::Protocol>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "legacy") return mcp_ns::Protocol::legacy;
  if (text == "auto") return mcp_ns::Protocol::auto_;
  if (text == "2026-07-28") return mcp_ns::Protocol::revision20260728;
  detail::mismatch("an MCP protocol", value);
}

Json Codec<mcp_ns::Protocol>::encode(mcp_ns::Protocol value) { return std::string(mcp_ns::toString(value)); }

mcp_ns::OAuthConfig Codec<mcp_ns::OAuthConfig>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::OAuthConfig out;
  out.client_id = fields.optional<std::string>("client_id");
  out.client_secret = fields.optional<std::string>("client_secret");
  out.scope = fields.optional<std::string>("scope");
  out.callback_port = fields.optional<int64_t>("callback_port");
  if (out.callback_port && (*out.callback_port < 1 || *out.callback_port > 65535))
    fields.fail("callback_port", "expected a port");
  out.redirect_uri = fields.optional<std::string>("redirect_uri");
  out.auth_server_metadata_url = fields.optional<std::string>("auth_server_metadata_url");
  return out;
}

Json Codec<mcp_ns::OAuthConfig>::encode(const mcp_ns::OAuthConfig &value) {
  Json out = Json::object();
  put(out, "client_id", value.client_id);
  put(out, "client_secret", value.client_secret);
  put(out, "scope", value.scope);
  put(out, "callback_port", value.callback_port);
  put(out, "redirect_uri", value.redirect_uri);
  put(out, "auth_server_metadata_url", value.auth_server_metadata_url);
  return out;
}

mcp_ns::OAuth Codec<mcp_ns::OAuth>::decode(const Json &value) {
  if (value.is_boolean()) {
    if (value.get<bool>()) detail::mismatch("an OAuth config or false", value);
    return false;
  }
  return Codec<mcp_ns::OAuthConfig>::decode(value);
}

Json Codec<mcp_ns::OAuth>::encode(const mcp_ns::OAuth &value) {
  if (const auto *config = std::get_if<mcp_ns::OAuthConfig>(&value))
    return Codec<mcp_ns::OAuthConfig>::encode(*config);
  return false;
}

mcp_ns::LocalConfig Codec<mcp_ns::LocalConfig>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "local") fields.fail("type", "expected local");
  mcp_ns::LocalConfig out;
  out.command = fields.required<std::vector<std::string>>("command");
  out.cwd = fields.optional<std::string>("cwd");
  out.environment = fields.optional<std::map<std::string, std::string>>("environment");
  out.disabled = fields.optional<bool>("disabled");
  out.codemode = fields.optional<bool>("codemode");
  out.timeout = fields.optional<mcp_ns::TimeoutConfig>("timeout");
  out.protocol = fields.optional<mcp_ns::Protocol>("protocol");
  out.pool = fields.optional<bool>("pool");
  return out;
}

Json Codec<mcp_ns::LocalConfig>::encode(const mcp_ns::LocalConfig &value) {
  Json out = Json::object();
  out["type"] = "local";
  out["command"] = value.command;
  put(out, "cwd", value.cwd);
  put(out, "environment", value.environment);
  put(out, "disabled", value.disabled);
  put(out, "codemode", value.codemode);
  put(out, "timeout", value.timeout);
  put(out, "protocol", value.protocol);
  put(out, "pool", value.pool);
  return out;
}

mcp_ns::RemoteConfig Codec<mcp_ns::RemoteConfig>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "remote") fields.fail("type", "expected remote");
  mcp_ns::RemoteConfig out;
  out.url = fields.required<std::string>("url");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  if (fields.has("oauth")) out.oauth = Codec<mcp_ns::OAuth>::decode(fields.value().at("oauth"));
  out.identity = fields.optional<std::string>("identity");
  out.disabled = fields.optional<bool>("disabled");
  out.codemode = fields.optional<bool>("codemode");
  out.timeout = fields.optional<mcp_ns::TimeoutConfig>("timeout");
  out.protocol = fields.optional<mcp_ns::Protocol>("protocol");
  out.pool = fields.optional<bool>("pool");
  return out;
}

Json Codec<mcp_ns::RemoteConfig>::encode(const mcp_ns::RemoteConfig &value) {
  Json out = Json::object();
  out["type"] = "remote";
  out["url"] = value.url;
  put(out, "headers", value.headers);
  if (value.oauth) out["oauth"] = encodeValue(*value.oauth);
  put(out, "identity", value.identity);
  put(out, "disabled", value.disabled);
  put(out, "codemode", value.codemode);
  put(out, "timeout", value.timeout);
  put(out, "protocol", value.protocol);
  put(out, "pool", value.pool);
  return out;
}

mcp_ns::ServerConfig Codec<mcp_ns::ServerConfig>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "local") return Codec<mcp_ns::LocalConfig>::decode(value);
  if (type == "remote") return Codec<mcp_ns::RemoteConfig>::decode(value);
  fields.fail("type", "unknown MCP server type");
}

Json Codec<mcp_ns::ServerConfig>::encode(const mcp_ns::ServerConfig &value) {
  return std::visit([](const auto &config) { return encodeValue(config); }, value);
}

mcp_ns::Status Codec<mcp_ns::Status>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::Status out;
  const std::string status = fields.required<std::string>("status");
  if (status == "connected") {
    out.status = mcp_ns::StatusKind::connected;
  } else if (status == "pending") {
    out.status = mcp_ns::StatusKind::pending;
  } else if (status == "disabled") {
    out.status = mcp_ns::StatusKind::disabled;
  } else if (status == "failed") {
    out.status = mcp_ns::StatusKind::failed;
    out.error = fields.required<std::string>("error");
  } else if (status == "needs_auth") {
    out.status = mcp_ns::StatusKind::needsAuth;
    out.error = fields.required<std::string>("error");
  } else {
    fields.fail("status", "unknown MCP status");
  }
  return out;
}

Json Codec<mcp_ns::Status>::encode(const mcp_ns::Status &value) {
  Json out = Json::object();
  out["status"] = mcp_ns::toString(value.status);
  if (value.status == mcp_ns::StatusKind::failed || value.status == mcp_ns::StatusKind::needsAuth)
    out["error"] = value.error;
  return out;
}

mcp_ns::SubscriptionStatus Codec<mcp_ns::SubscriptionStatus>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::SubscriptionStatus out;
  const std::string status = fields.required<std::string>("status");
  if (status == "pending") {
    out.status = mcp_ns::SubscriptionStatusKind::pending;
  } else if (status == "active") {
    out.status = mcp_ns::SubscriptionStatusKind::active;
  } else if (status == "ended") {
    const std::string reason = fields.required<std::string>("reason");
    if (reason == "unavailable") {
      out.status = mcp_ns::SubscriptionStatusKind::endedUnavailable;
    } else if (reason == "terminated" || reason == "rejected") {
      out.status = reason == "terminated" ? mcp_ns::SubscriptionStatusKind::endedTerminated
                                          : mcp_ns::SubscriptionStatusKind::endedRejected;
      const Json error = fields.value().contains("error") ? fields.value().at("error") : Json();
      if (!fields.value().contains("error")) fields.fail("error", "missing required property");
      ObjectDecoder errorFields(error);
      mcp_ns::SubscriptionError parsed;
      parsed.code = errorFields.required<double>("code");
      parsed.message = errorFields.required<std::string>("message");
      out.error = parsed;
    } else {
      fields.fail("reason", "unknown subscription ending");
    }
  } else {
    fields.fail("status", "unknown subscription status");
  }
  return out;
}

Json Codec<mcp_ns::SubscriptionStatus>::encode(const mcp_ns::SubscriptionStatus &value) {
  Json out = Json::object();
  switch (value.status) {
    case mcp_ns::SubscriptionStatusKind::pending:
      out["status"] = "pending";
      break;
    case mcp_ns::SubscriptionStatusKind::active:
      out["status"] = "active";
      break;
    case mcp_ns::SubscriptionStatusKind::endedUnavailable:
      out["status"] = "ended";
      out["reason"] = "unavailable";
      break;
    case mcp_ns::SubscriptionStatusKind::endedTerminated:
    case mcp_ns::SubscriptionStatusKind::endedRejected: {
      out["status"] = "ended";
      out["reason"] = value.status == mcp_ns::SubscriptionStatusKind::endedTerminated ? "terminated" : "rejected";
      const auto &error = value.error.value_or(mcp_ns::SubscriptionError{});
      out["error"] = Json{{"code", error.code}, {"message", error.message}};
      break;
    }
  }
  return out;
}

mcp_ns::Server Codec<mcp_ns::Server>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::Server out;
  out.name = fields.required<std::string>("name");
  out.status = fields.required<mcp_ns::Status>("status");
  out.title = fields.optional<std::string>("title");
  out.integrationID = fields.optional<std::string>("integrationID");
  return out;
}

Json Codec<mcp_ns::Server>::encode(const mcp_ns::Server &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["status"] = encodeValue(value.status);
  put(out, "title", value.title);
  put(out, "integrationID", value.integrationID);
  return out;
}

mcp_ns::Resource Codec<mcp_ns::Resource>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::Resource out;
  out.server = fields.required<std::string>("server");
  out.name = fields.required<std::string>("name");
  out.uri = fields.required<std::string>("uri");
  out.description = fields.optional<std::string>("description");
  out.mimeType = fields.optional<std::string>("mimeType");
  return out;
}

Json Codec<mcp_ns::Resource>::encode(const mcp_ns::Resource &value) {
  Json out = Json::object();
  out["server"] = value.server;
  out["name"] = value.name;
  out["uri"] = value.uri;
  put(out, "description", value.description);
  put(out, "mimeType", value.mimeType);
  return out;
}

mcp_ns::ResourceTemplate Codec<mcp_ns::ResourceTemplate>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::ResourceTemplate out;
  out.server = fields.required<std::string>("server");
  out.name = fields.required<std::string>("name");
  out.uriTemplate = fields.required<std::string>("uriTemplate");
  out.description = fields.optional<std::string>("description");
  out.mimeType = fields.optional<std::string>("mimeType");
  return out;
}

Json Codec<mcp_ns::ResourceTemplate>::encode(const mcp_ns::ResourceTemplate &value) {
  Json out = Json::object();
  out["server"] = value.server;
  out["name"] = value.name;
  out["uriTemplate"] = value.uriTemplate;
  put(out, "description", value.description);
  put(out, "mimeType", value.mimeType);
  return out;
}

mcp_ns::ResourceCatalog Codec<mcp_ns::ResourceCatalog>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::ResourceCatalog out;
  out.resources = fields.required<std::vector<mcp_ns::Resource>>("resources");
  out.templates = fields.required<std::vector<mcp_ns::ResourceTemplate>>("templates");
  return out;
}

Json Codec<mcp_ns::ResourceCatalog>::encode(const mcp_ns::ResourceCatalog &value) {
  Json out = Json::object();
  out["resources"] = encodeValue(value.resources);
  out["templates"] = encodeValue(value.templates);
  return out;
}

mcp_ns::ResourceContentPart Codec<mcp_ns::ResourceContentPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "text") {
    mcp_ns::TextPart out;
    out.uri = fields.required<std::string>("uri");
    out.text = fields.required<std::string>("text");
    out.mimeType = fields.optional<std::string>("mimeType");
    out.meta = fields.optional<mcp_ns::Meta>("_meta");
    return out;
  }
  if (type == "blob") {
    mcp_ns::BlobPart out;
    out.uri = fields.required<std::string>("uri");
    out.blob = fields.required<std::string>("blob");
    out.mimeType = fields.optional<std::string>("mimeType");
    out.meta = fields.optional<mcp_ns::Meta>("_meta");
    return out;
  }
  fields.fail("type", "unknown resource content type");
}

Json Codec<mcp_ns::ResourceContentPart>::encode(const mcp_ns::ResourceContentPart &value) {
  return std::visit(
      [](const auto &part) {
        using T = std::decay_t<decltype(part)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, mcp_ns::TextPart>) {
          out["type"] = "text";
          out["uri"] = part.uri;
          out["text"] = part.text;
        } else {
          out["type"] = "blob";
          out["uri"] = part.uri;
          out["blob"] = part.blob;
        }
        put(out, "mimeType", part.mimeType);
        put(out, "_meta", part.meta);
        return out;
      },
      value);
}

mcp_ns::ResourceContent Codec<mcp_ns::ResourceContent>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::ResourceContent out;
  out.server = fields.required<std::string>("server");
  out.uri = fields.required<std::string>("uri");
  out.contents = fields.required<std::vector<mcp_ns::ResourceContentPart>>("contents");
  return out;
}

Json Codec<mcp_ns::ResourceContent>::encode(const mcp_ns::ResourceContent &value) {
  Json out = Json::object();
  out["server"] = value.server;
  out["uri"] = value.uri;
  out["contents"] = encodeValue(value.contents);
  return out;
}

mcp_ns::AppCallResult Codec<mcp_ns::AppCallResult>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mcp_ns::AppCallResult out;
  out.isError = fields.required<bool>("isError");
  out.content = fields.required<std::vector<mcp_ns::Meta>>("content");
  out.structuredContent = optionalJson(fields, "structuredContent");
  out.meta = fields.optional<mcp_ns::Meta>("_meta");
  return out;
}

Json Codec<mcp_ns::AppCallResult>::encode(const mcp_ns::AppCallResult &value) {
  Json out = Json::object();
  out["isError"] = value.isError;
  out["content"] = encodeValue(value.content);
  if (value.structuredContent) out["structuredContent"] = *value.structuredContent;
  put(out, "_meta", value.meta);
  return out;
}

}  // namespace lazycode::schema
