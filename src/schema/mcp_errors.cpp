#include "schema/mcp_errors.hpp"

namespace lazycode::schema::mcp_errors {

std::string_view toString(Refusal value) { return value == Refusal::answered ? "answered" : "missing"; }

std::string SessionExpiredError::message() const { return "MCP server session expired: " + server; }

std::string RequestInterruptedError::message() const {
  return "MCP request to " + server + " was interrupted when the connection was replaced";
}

std::string ReplyLostError::message() const {
  return "MCP request to " + server + " lost its reply: the response stream ended and could not be resumed";
}

std::string_view toString(SkillCheck value) {
  switch (value) {
    case SkillCheck::unlisted: return "unlisted";
    case SkillCheck::size: return "size";
    case SkillCheck::digest: return "digest";
    case SkillCheck::frontmatter: return "frontmatter";
  }
  return "unlisted";
}

}  // namespace lazycode::schema::mcp_errors

namespace lazycode::schema {
namespace me = mcp_errors;

namespace {

void requireTag(ObjectDecoder &fields, std::string_view expected) {
  if (fields.required<std::string>("_tag") != expected) {
    fields.fail("_tag", "expected " + std::string(expected));
  }
}

}  // namespace

me::Refusal Codec<me::Refusal>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "answered") return me::Refusal::answered;
  if (text == "missing") return me::Refusal::missing;
  detail::mismatch("a refusal", value);
}

Json Codec<me::Refusal>::encode(me::Refusal value) { return std::string(me::toString(value)); }

me::NeedsAuthError Codec<me::NeedsAuthError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, me::NeedsAuthError::type);
  me::NeedsAuthError out;
  out.server = fields.required<std::string>("server");
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<me::NeedsAuthError>::encode(const me::NeedsAuthError &value) {
  Json out = Json::object();
  out["_tag"] = me::NeedsAuthError::type;
  out["server"] = value.server;
  out["message"] = value.message;
  return out;
}

me::InvalidConfigError Codec<me::InvalidConfigError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, me::InvalidConfigError::type);
  me::InvalidConfigError out;
  out.server = fields.required<std::string>("server");
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<me::InvalidConfigError>::encode(const me::InvalidConfigError &value) {
  Json out = Json::object();
  out["_tag"] = me::InvalidConfigError::type;
  out["server"] = value.server;
  out["message"] = value.message;
  return out;
}

me::ConnectError Codec<me::ConnectError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, me::ConnectError::type);
  me::ConnectError out;
  out.server = fields.required<std::string>("server");
  out.message = fields.required<std::string>("message");
  out.refusal = fields.optional<me::Refusal>("refusal");
  return out;
}

Json Codec<me::ConnectError>::encode(const me::ConnectError &value) {
  Json out = Json::object();
  out["_tag"] = me::ConnectError::type;
  out["server"] = value.server;
  out["message"] = value.message;
  put(out, "refusal", value.refusal);
  return out;
}

me::SessionExpiredError Codec<me::SessionExpiredError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, me::SessionExpiredError::type);
  me::SessionExpiredError out;
  out.server = fields.required<std::string>("server");
  return out;
}

Json Codec<me::SessionExpiredError>::encode(const me::SessionExpiredError &value) {
  Json out = Json::object();
  out["_tag"] = me::SessionExpiredError::type;
  out["server"] = value.server;
  return out;
}

me::RequestInterruptedError Codec<me::RequestInterruptedError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, me::RequestInterruptedError::type);
  me::RequestInterruptedError out;
  out.server = fields.required<std::string>("server");
  return out;
}

Json Codec<me::RequestInterruptedError>::encode(const me::RequestInterruptedError &value) {
  Json out = Json::object();
  out["_tag"] = me::RequestInterruptedError::type;
  out["server"] = value.server;
  return out;
}

me::ReplyLostError Codec<me::ReplyLostError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, me::ReplyLostError::type);
  me::ReplyLostError out;
  out.server = fields.required<std::string>("server");
  return out;
}

Json Codec<me::ReplyLostError>::encode(const me::ReplyLostError &value) {
  Json out = Json::object();
  out["_tag"] = me::ReplyLostError::type;
  out["server"] = value.server;
  return out;
}

me::SkillCheck Codec<me::SkillCheck>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "unlisted") return me::SkillCheck::unlisted;
  if (text == "size") return me::SkillCheck::size;
  if (text == "digest") return me::SkillCheck::digest;
  if (text == "frontmatter") return me::SkillCheck::frontmatter;
  detail::mismatch("a skill mismatch check", value);
}

Json Codec<me::SkillCheck>::encode(me::SkillCheck value) { return std::string(me::toString(value)); }

me::SkillMismatchError Codec<me::SkillMismatchError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, me::SkillMismatchError::type);
  me::SkillMismatchError out;
  out.uri = fields.required<std::string>("uri");
  out.check = fields.required<me::SkillCheck>("check");
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<me::SkillMismatchError>::encode(const me::SkillMismatchError &value) {
  Json out = Json::object();
  out["_tag"] = me::SkillMismatchError::type;
  out["uri"] = value.uri;
  out["check"] = me::toString(value.check);
  out["message"] = value.message;
  return out;
}

}  // namespace lazycode::schema
