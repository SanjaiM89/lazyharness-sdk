#include "schema/connection.hpp"

namespace lazycode::schema::connection {

std::string_view toString(Method method) {
  switch (method) {
    case Method::key: return "key";
    case Method::oauth: return "oauth";
    case Method::external: return "external";
  }
  return "key";
}

namespace {

Method methodFromString(const std::string &value) {
  if (value == "oauth") return Method::oauth;
  if (value == "external") return Method::external;
  return Method::key;
}

}  // namespace

std::optional<std::string> key(const Info &connection) {
  if (const auto *credential = std::get_if<CredentialInfo>(&connection)) {
    return "credential:" + credential->id;
  }
  return "env:" + std::get<EnvInfo>(connection).name;
}

std::optional<std::string> key(const CredentialInfo &connection) { return "credential:" + connection.id; }

std::optional<std::string> key(const EnvInfo &connection) { return "env:" + connection.name; }

std::optional<std::string> key(const std::optional<Info> &connection) {
  if (!connection) return std::nullopt;
  return key(*connection);
}

}  // namespace lazycode::schema::connection

namespace lazycode::schema {
namespace conn = connection;

conn::Status Codec<conn::Status>::decode(const Json &value) {
  ObjectDecoder fields(value);
  conn::Status out;
  out.status = fields.required<std::string>("status");
  if (out.status != "needs_auth") fields.fail("status", "expected needs_auth");
  out.message = fields.required<std::string>("message");
  out.url = fields.optional<std::string>("url");
  return out;
}

Json Codec<conn::Status>::encode(const conn::Status &value) {
  Json out = Json::object();
  out["status"] = value.status;
  out["message"] = value.message;
  put(out, "url", value.url);
  return out;
}

conn::Experimental Codec<conn::Experimental>::decode(const Json &value) {
  ObjectDecoder fields(value);
  conn::Experimental out;
  out.identity = fields.optional<std::string>("identity");
  return out;
}

Json Codec<conn::Experimental>::encode(const conn::Experimental &value) {
  Json out = Json::object();
  put(out, "identity", value.identity);
  return out;
}

conn::CredentialInfo Codec<conn::CredentialInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  conn::CredentialInfo out;
  if (fields.required<std::string>("type") != "credential") fields.fail("type", "expected credential");
  out.id = fields.required<std::string>("id");
  out.label = fields.required<std::string>("label");
  const std::string method = fields.required<std::string>("method");
  if (method != "key" && method != "oauth" && method != "external") fields.fail("method", "unknown method");
  out.method = conn::methodFromString(method);
  out.status = fields.optional<conn::Status>("status");
  out.experimental = fields.optional<conn::Experimental>("experimental");
  return out;
}

Json Codec<conn::CredentialInfo>::encode(const conn::CredentialInfo &value) {
  Json out = Json::object();
  out["type"] = "credential";
  out["id"] = value.id;
  out["label"] = value.label;
  out["method"] = conn::toString(value.method);
  put(out, "status", value.status);
  put(out, "experimental", value.experimental);
  return out;
}

conn::EnvInfo Codec<conn::EnvInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  conn::EnvInfo out;
  if (fields.required<std::string>("type") != "env") fields.fail("type", "expected env");
  out.name = fields.required<std::string>("name");
  out.status = fields.optional<conn::Status>("status");
  return out;
}

Json Codec<conn::EnvInfo>::encode(const conn::EnvInfo &value) {
  Json out = Json::object();
  out["type"] = "env";
  out["name"] = value.name;
  put(out, "status", value.status);
  return out;
}

conn::Info Codec<conn::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "credential") return decodeValue<conn::CredentialInfo>(value);
  if (type == "env") return decodeValue<conn::EnvInfo>(value);
  fields.fail("type", "unknown connection info type");
}

Json Codec<conn::Info>::encode(const conn::Info &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

}  // namespace lazycode::schema
