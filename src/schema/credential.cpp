#include "schema/credential.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::credential {
namespace {

std::optional<Metadata> decodeMetadata(ObjectDecoder &fields) { return fields.optional<Metadata>("metadata"); }

}  // namespace

ID createID() { return "cred_" + identifier::ascending(); }

namespace events {

using event::field;

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "credential.updated",
      .schema = {field<std::string>("integrationID"), field<std::string>("credentialID")},
  });
  return definition;
}

const event::Definition &Switched() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "credential.switched",
      .schema = {field<std::string>("integrationID"), field<std::optional<std::string>>("credentialID")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated(), Switched()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::credential

namespace lazycode::schema {
namespace cred = credential;

cred::OAuth Codec<cred::OAuth>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "oauth") fields.fail("type", "expected oauth");
  cred::OAuth out;
  out.methodID = fields.required<std::string>("methodID");
  out.refresh = fields.required<std::string>("refresh");
  out.access = fields.required<std::string>("access");
  out.expires = fields.required<int64_t>("expires");
  if (out.expires < 0) fields.fail("expires", "expected a non-negative integer");
  out.metadata = cred::decodeMetadata(fields);
  return out;
}

Json Codec<cred::OAuth>::encode(const cred::OAuth &value) {
  Json out = Json::object();
  out["type"] = "oauth";
  put(out, "methodID", value.methodID);
  put(out, "refresh", value.refresh);
  put(out, "access", value.access);
  put(out, "expires", value.expires);
  put(out, "metadata", value.metadata);
  return out;
}

cred::Key Codec<cred::Key>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "key") fields.fail("type", "expected key");
  cred::Key out;
  out.key = fields.required<std::string>("key");
  out.metadata = cred::decodeMetadata(fields);
  return out;
}

Json Codec<cred::Key>::encode(const cred::Key &value) {
  Json out = Json::object();
  out["type"] = "key";
  put(out, "key", value.key);
  put(out, "metadata", value.metadata);
  return out;
}

cred::External Codec<cred::External>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "external") fields.fail("type", "expected external");
  cred::External out;
  out.methodID = fields.required<std::string>("methodID");
  out.metadata = cred::decodeMetadata(fields);
  return out;
}

Json Codec<cred::External>::encode(const cred::External &value) {
  Json out = Json::object();
  out["type"] = "external";
  put(out, "methodID", value.methodID);
  put(out, "metadata", value.metadata);
  return out;
}

cred::Value Codec<cred::Value>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "oauth") return decodeValue<cred::OAuth>(value);
  if (type == "key") return decodeValue<cred::Key>(value);
  if (type == "external") return decodeValue<cred::External>(value);
  fields.fail("type", "unknown credential type");
}

Json Codec<cred::Value>::encode(const cred::Value &value) { return std::visit([](const auto &item) { return encodeValue(item); }, value); }

cred::Entry Codec<cred::Entry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cred::Entry out;
  out.id = fields.required<std::string>("id");
  out.integrationID = fields.required<std::string>("integrationID");
  out.label = fields.required<std::string>("label");
  out.active = fields.required<bool>("active");
  out.value = fields.required<cred::Value>("value");
  return out;
}

Json Codec<cred::Entry>::encode(const cred::Entry &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "integrationID", value.integrationID);
  put(out, "label", value.label);
  put(out, "active", value.active);
  put(out, "value", value.value);
  return out;
}

cred::CreateInput Codec<cred::CreateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cred::CreateInput out;
  out.id = fields.optional<std::string>("id");
  out.integrationID = fields.required<std::string>("integrationID");
  out.label = fields.optional<std::string>("label");
  out.value = fields.required<cred::Value>("value");
  out.activate = fields.optional<bool>("activate");
  return out;
}

Json Codec<cred::CreateInput>::encode(const cred::CreateInput &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "integrationID", value.integrationID);
  put(out, "label", value.label);
  put(out, "value", value.value);
  put(out, "activate", value.activate);
  return out;
}

}  // namespace lazycode::schema
