#include "schema/permission.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::permission {

bool isValidID(std::string_view value) { return value.starts_with("per"); }

ID createID(std::optional<ID> id) { return id ? *id : "per_" + identifier::ascending(); }

std::string_view toString(Effect value) {
  switch (value) {
    case Effect::allow: return "allow";
    case Effect::deny: return "deny";
    case Effect::ask: return "ask";
  }
  return "ask";
}

std::optional<Effect> effectFromString(std::string_view value) {
  if (value == "allow") return Effect::allow;
  if (value == "deny") return Effect::deny;
  if (value == "ask") return Effect::ask;
  return std::nullopt;
}

std::string_view toString(Reply value) {
  switch (value) {
    case Reply::once: return "once";
    case Reply::always: return "always";
    case Reply::reject: return "reject";
  }
  return "reject";
}

std::optional<Reply> replyFromString(std::string_view value) {
  if (value == "once") return Reply::once;
  if (value == "always") return Reply::always;
  if (value == "reject") return Reply::reject;
  return std::nullopt;
}

namespace events {

using event::field;

const event::Definition &Asked() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "permission.asked",
      .schema =
          {
              field<std::string>("id"),
              field<std::string>("sessionID"),
              field<std::string>("action"),
              field<std::vector<std::string>>("resources"),
              event::optionalField<std::vector<std::string>>("save"),
              event::optionalField<std::map<std::string, Json>>("metadata"),
              event::optionalField<Source>("source"),
              event::optionalField<std::string>("message"),
          },
  });
  return definition;
}

const event::Definition &Replied() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "permission.replied",
      .schema =
          {
              field<std::string>("sessionID"),
              field<std::string>("requestID"),
              field<Reply>("reply"),
          },
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Asked(), Replied()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::permission

namespace lazycode::schema {
namespace perm = permission;

perm::Effect Codec<perm::Effect>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = perm::effectFromString(text);
  if (!parsed) detail::mismatch("a permission effect", value);
  return *parsed;
}

Json Codec<perm::Effect>::encode(perm::Effect value) { return std::string(perm::toString(value)); }

perm::Reply Codec<perm::Reply>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = perm::replyFromString(text);
  if (!parsed) detail::mismatch("a permission reply", value);
  return *parsed;
}

Json Codec<perm::Reply>::encode(perm::Reply value) { return std::string(perm::toString(value)); }

perm::Source Codec<perm::Source>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "tool") fields.fail("type", "expected tool");
  perm::Source out;
  out.messageID = fields.required<std::string>("messageID");
  out.id = fields.required<std::string>("id");
  return out;
}

Json Codec<perm::Source>::encode(const perm::Source &value) {
  Json out = Json::object();
  out["type"] = "tool";
  out["messageID"] = value.messageID;
  out["id"] = value.id;
  return out;
}

perm::Request Codec<perm::Request>::decode(const Json &value) {
  ObjectDecoder fields(value);
  perm::Request out;
  out.id = fields.required<std::string>("id");
  if (!perm::isValidID(out.id)) fields.fail("id", "expected a per permission id");
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  out.action = fields.required<std::string>("action");
  out.resources = fields.required<std::vector<std::string>>("resources");
  out.save = fields.optional<std::vector<std::string>>("save");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  out.source = fields.optional<perm::Source>("source");
  out.message = fields.optional<std::string>("message");
  return out;
}

Json Codec<perm::Request>::encode(const perm::Request &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["sessionID"] = value.sessionID;
  out["action"] = value.action;
  out["resources"] = value.resources;
  put(out, "save", value.save);
  put(out, "metadata", value.metadata);
  put(out, "source", value.source);
  put(out, "message", value.message);
  return out;
}

perm::Rule Codec<perm::Rule>::decode(const Json &value) {
  ObjectDecoder fields(value);
  perm::Rule out;
  out.action = fields.required<std::string>("action");
  out.resource = fields.required<std::string>("resource");
  out.effect = fields.required<perm::Effect>("effect");
  return out;
}

Json Codec<perm::Rule>::encode(const perm::Rule &value) {
  Json out = Json::object();
  out["action"] = value.action;
  out["resource"] = value.resource;
  out["effect"] = perm::toString(value.effect);
  return out;
}

}  // namespace lazycode::schema
