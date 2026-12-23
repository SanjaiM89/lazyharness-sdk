#include "schema/v1/permission.hpp"

#include "schema/identifier.hpp"
#include "schema/session_id.hpp"

namespace lazycode::schema::permission_v1 {

bool isValidID(std::string_view value) { return value.starts_with("per"); }

ID ascending(std::optional<ID> id) { return id ? *id : "per_" + identifier::ascending(); }

std::string_view toString(Action value) {
  switch (value) {
    case Action::allow: return "allow";
    case Action::deny: return "deny";
    case Action::ask: return "ask";
  }
  return "ask";
}

std::string_view toString(Reply value) {
  switch (value) {
    case Reply::once: return "once";
    case Reply::always: return "always";
    case Reply::reject: return "reject";
  }
  return "once";
}

namespace events {

using event::field;
using event::optionalField;

const event::Definition &Asked() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "permission.asked",
      .schema = {field<ID>("id"), field<std::string>("sessionID"), field<std::string>("permission"),
                 field<std::vector<std::string>>("patterns"), field<std::map<std::string, Json>>("metadata"),
                 field<std::vector<std::string>>("always"), optionalField<Tool>("tool")},
  });
  return definition;
}

const event::Definition &Replied() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "permission.replied",
      .schema = {field<std::string>("sessionID"), field<ID>("requestID"), field<Reply>("reply")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Asked(), Replied()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::permission_v1

namespace lazycode::schema {
namespace pv1 = permission_v1;

namespace {

void requireRequestIDs(ObjectDecoder &fields, const std::string &id, const std::string &sessionID) {
  if (!pv1::isValidID(id)) fields.fail("id", "expected a per permission id");
  if (!session_id::isValid(sessionID)) fields.fail("sessionID", "expected a ses session id");
}

}  // namespace

pv1::Action Codec<pv1::Action>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "allow") return pv1::Action::allow;
  if (text == "deny") return pv1::Action::deny;
  if (text == "ask") return pv1::Action::ask;
  detail::mismatch("a permission action", value);
}

Json Codec<pv1::Action>::encode(pv1::Action value) { return std::string(pv1::toString(value)); }

pv1::Rule Codec<pv1::Rule>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pv1::Rule out;
  out.permission = fields.required<std::string>("permission");
  out.pattern = fields.required<std::string>("pattern");
  out.action = fields.required<pv1::Action>("action");
  return out;
}

Json Codec<pv1::Rule>::encode(const pv1::Rule &value) {
  return Json{{"permission", value.permission}, {"pattern", value.pattern}, {"action", pv1::toString(value.action)}};
}

pv1::Tool Codec<pv1::Tool>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pv1::Tool out;
  out.messageID = fields.required<std::string>("messageID");
  out.callID = fields.required<std::string>("callID");
  return out;
}

Json Codec<pv1::Tool>::encode(const pv1::Tool &value) {
  return Json{{"messageID", value.messageID}, {"callID", value.callID}};
}

pv1::Request Codec<pv1::Request>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pv1::Request out;
  out.id = fields.required<std::string>("id");
  out.sessionID = fields.required<std::string>("sessionID");
  requireRequestIDs(fields, out.id, out.sessionID);
  out.permission = fields.required<std::string>("permission");
  out.patterns = fields.required<std::vector<std::string>>("patterns");
  out.metadata = fields.required<std::map<std::string, Json>>("metadata");
  out.always = fields.required<std::vector<std::string>>("always");
  out.tool = fields.optional<pv1::Tool>("tool");
  return out;
}

Json Codec<pv1::Request>::encode(const pv1::Request &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["sessionID"] = value.sessionID;
  out["permission"] = value.permission;
  out["patterns"] = encodeValue(value.patterns);
  out["metadata"] = encodeValue(value.metadata);
  out["always"] = encodeValue(value.always);
  put(out, "tool", value.tool);
  return out;
}

pv1::Reply Codec<pv1::Reply>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "once") return pv1::Reply::once;
  if (text == "always") return pv1::Reply::always;
  if (text == "reject") return pv1::Reply::reject;
  detail::mismatch("a permission reply", value);
}

Json Codec<pv1::Reply>::encode(pv1::Reply value) { return std::string(pv1::toString(value)); }

pv1::ReplyBody Codec<pv1::ReplyBody>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pv1::ReplyBody out;
  out.reply = fields.required<pv1::Reply>("reply");
  out.message = fields.optional<std::string>("message");
  return out;
}

Json Codec<pv1::ReplyBody>::encode(const pv1::ReplyBody &value) {
  Json out = Json::object();
  out["reply"] = pv1::toString(value.reply);
  put(out, "message", value.message);
  return out;
}

pv1::Approval Codec<pv1::Approval>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pv1::Approval out;
  out.projectID = fields.required<std::string>("projectID");
  out.patterns = fields.required<std::vector<std::string>>("patterns");
  return out;
}

Json Codec<pv1::Approval>::encode(const pv1::Approval &value) {
  return Json{{"projectID", value.projectID}, {"patterns", encodeValue(value.patterns)}};
}

pv1::AskInput Codec<pv1::AskInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pv1::AskInput out;
  out.id = fields.optional<std::string>("id");
  if (out.id && !pv1::isValidID(*out.id)) fields.fail("id", "expected a per permission id");
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  out.permission = fields.required<std::string>("permission");
  out.patterns = fields.required<std::vector<std::string>>("patterns");
  out.metadata = fields.required<std::map<std::string, Json>>("metadata");
  out.always = fields.required<std::vector<std::string>>("always");
  out.tool = fields.optional<pv1::Tool>("tool");
  out.ruleset = fields.required<pv1::Ruleset>("ruleset");
  return out;
}

Json Codec<pv1::AskInput>::encode(const pv1::AskInput &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["sessionID"] = value.sessionID;
  out["permission"] = value.permission;
  out["patterns"] = encodeValue(value.patterns);
  out["metadata"] = encodeValue(value.metadata);
  out["always"] = encodeValue(value.always);
  put(out, "tool", value.tool);
  out["ruleset"] = encodeValue(value.ruleset);
  return out;
}

pv1::ReplyInput Codec<pv1::ReplyInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pv1::ReplyInput out;
  out.requestID = fields.required<std::string>("requestID");
  if (!pv1::isValidID(out.requestID)) fields.fail("requestID", "expected a per permission id");
  out.reply = fields.required<pv1::Reply>("reply");
  out.message = fields.optional<std::string>("message");
  return out;
}

Json Codec<pv1::ReplyInput>::encode(const pv1::ReplyInput &value) {
  Json out = Json::object();
  out["requestID"] = value.requestID;
  out["reply"] = pv1::toString(value.reply);
  put(out, "message", value.message);
  return out;
}

}  // namespace lazycode::schema
