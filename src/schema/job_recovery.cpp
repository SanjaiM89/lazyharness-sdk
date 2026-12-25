#include "schema/job_recovery.hpp"

#include <string>
#include <type_traits>
#include <utility>

namespace lazycode::schema {

namespace jr = job_recovery;

namespace {

session_id::SessionID requireSessionID(ObjectDecoder &fields, std::string_view key) {
  auto value = fields.required<std::string>(key);
  if (!session_id::isValid(value)) fields.fail(key, "expected a ses session id");
  return value;
}

void requireKind(ObjectDecoder &fields, std::string_view expected) {
  const std::string kind = fields.required<std::string>("kind");
  if (kind != expected) fields.fail("kind", "expected " + std::string(expected));
}

jr::Shell decodeShellFields(ObjectDecoder &fields) {
  jr::Shell out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.shellID = fields.required<std::string>("shellID");
  out.command = fields.required<std::string>("command");
  out.persistent = fields.optional<bool>("persistent");
  return out;
}

jr::Image decodeImageFields(ObjectDecoder &fields) {
  jr::Image out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.path = fields.required<std::string>("path");
  out.model = fields.required<std::string>("model");
  return out;
}

jr::Video decodeVideoFields(ObjectDecoder &fields) {
  jr::Video out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.path = fields.required<std::string>("path");
  return out;
}

jr::CodeMode decodeCodeModeFields(ObjectDecoder &fields) {
  jr::CodeMode out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.jobID = fields.required<std::string>("jobID");
  return out;
}

struct SubagentFields {
  session_id::SessionID childSessionID;
  std::string agent;
  std::string description;
};

SubagentFields decodeSubagentFields(ObjectDecoder &fields) {
  SubagentFields out;
  out.childSessionID = requireSessionID(fields, "childSessionID");
  out.agent = fields.required<std::string>("agent");
  out.description = fields.required<std::string>("description");
  return out;
}

Json encodeTarget(const jr::Target &value) {
  Json out = Json::object();
  out["base"] = encode(value.base);
  put(out, "cwd", value.cwd);
  put(out, "agent", value.agent);
  out["messageID"] = value.messageID;
  out["callID"] = value.callID;
  out["authorizedExternal"] = encode(value.authorizedExternal);
  return out;
}

Json encodeVideoRecoveryFields(const jr::VideoRecovery &value) {
  Json out = Json::object();
  out["sessionID"] = value.sessionID;
  out["path"] = value.path;
  out["videoID"] = value.videoID;
  put(out, "target", value.target);
  return out;
}

Json encodeSubagentFields(const SubagentFields &fields) {
  Json out = Json::object();
  out["childSessionID"] = fields.childSessionID;
  out["agent"] = fields.agent;
  out["description"] = fields.description;
  return out;
}

}  // namespace

jr::Shell Codec<jr::Shell>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireKind(fields, "shell");
  return decodeShellFields(fields);
}

Json Codec<jr::Shell>::encode(const jr::Shell &value) {
  Json out = Json::object();
  out["kind"] = "shell";
  out["sessionID"] = value.sessionID;
  out["shellID"] = value.shellID;
  out["command"] = value.command;
  put(out, "persistent", value.persistent);
  return out;
}

jr::Image Codec<jr::Image>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireKind(fields, "image");
  return decodeImageFields(fields);
}

Json Codec<jr::Image>::encode(const jr::Image &value) {
  Json out = Json::object();
  out["kind"] = "image";
  out["sessionID"] = value.sessionID;
  out["path"] = value.path;
  out["model"] = value.model;
  return out;
}

jr::Video Codec<jr::Video>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireKind(fields, "video");
  return decodeVideoFields(fields);
}

Json Codec<jr::Video>::encode(const jr::Video &value) {
  Json out = Json::object();
  out["kind"] = "video";
  out["sessionID"] = value.sessionID;
  out["path"] = value.path;
  return out;
}

jr::CodeMode Codec<jr::CodeMode>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireKind(fields, "codemode");
  return decodeCodeModeFields(fields);
}

Json Codec<jr::CodeMode>::encode(const jr::CodeMode &value) {
  Json out = Json::object();
  out["kind"] = "codemode";
  out["sessionID"] = value.sessionID;
  out["jobID"] = value.jobID;
  return out;
}

jr::Subagent Codec<jr::Subagent>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireKind(fields, "subagent");
  auto subagent = decodeSubagentFields(fields);
  jr::Subagent out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.childSessionID = std::move(subagent.childSessionID);
  out.agent = std::move(subagent.agent);
  out.description = std::move(subagent.description);
  return out;
}

Json Codec<jr::Subagent>::encode(const jr::Subagent &value) {
  Json out = encodeSubagentFields(SubagentFields{value.childSessionID, value.agent, value.description});
  out["kind"] = "subagent";
  out["sessionID"] = value.sessionID;
  return out;
}

jr::OutstandingItem Codec<jr::OutstandingItem>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string kind = fields.required<std::string>("kind");
  if (kind == "shell") return decodeShellFields(fields);
  if (kind == "image") return decodeImageFields(fields);
  if (kind == "video") return decodeVideoFields(fields);
  if (kind == "codemode") return decodeCodeModeFields(fields);
  if (kind == "subagent") {
    auto subagent = decodeSubagentFields(fields);
    jr::Subagent out;
    out.sessionID = requireSessionID(fields, "sessionID");
    out.childSessionID = std::move(subagent.childSessionID);
    out.agent = std::move(subagent.agent);
    out.description = std::move(subagent.description);
    return out;
  }
  fields.fail("kind", "unknown outstanding item kind");
}

Json Codec<jr::OutstandingItem>::encode(const jr::OutstandingItem &value) {
  return std::visit([](const auto &item) { return encodeValue<std::decay_t<decltype(item)>>(item); }, value);
}

jr::Target Codec<jr::Target>::decode(const Json &value) {
  ObjectDecoder fields(value);
  jr::Target out;
  out.base = fields.required<environment::Place>("base");
  out.cwd = fields.optional<environment::Place>("cwd");
  out.agent = fields.optional<agent::ID>("agent");
  out.messageID = fields.required<std::string>("messageID");
  if (!session_message::isValidID(out.messageID)) fields.fail("messageID", "expected a msg_ message id");
  out.callID = fields.required<std::string>("callID");
  out.authorizedExternal = fields.required<std::vector<std::string>>("authorizedExternal");
  return out;
}

Json Codec<jr::Target>::encode(const jr::Target &value) { return encodeTarget(value); }

jr::VideoRecovery Codec<jr::VideoRecovery>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireKind(fields, "video");
  jr::VideoRecovery out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.path = fields.required<std::string>("path");
  out.videoID = fields.required<std::string>("videoID");
  if (!generate::isValidVideoID(out.videoID)) fields.fail("videoID", "expected a video id");
  out.target = fields.optional<jr::Target>("target");
  return out;
}

Json Codec<jr::VideoRecovery>::encode(const jr::VideoRecovery &value) {
  Json out = encodeVideoRecoveryFields(value);
  out["kind"] = "video";
  return out;
}

jr::SubagentRecovery Codec<jr::SubagentRecovery>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireKind(fields, "subagent");
  auto subagent = decodeSubagentFields(fields);
  jr::SubagentRecovery out;
  out.childSessionID = std::move(subagent.childSessionID);
  out.agent = std::move(subagent.agent);
  out.description = std::move(subagent.description);
  out.parentSessionID = requireSessionID(fields, "parentSessionID");
  out.outstanding = fields.optional<std::vector<jr::OutstandingItem>>("outstanding");
  out.afterSeq = fields.optional<double>("afterSeq");
  return out;
}

Json Codec<jr::SubagentRecovery>::encode(const jr::SubagentRecovery &value) {
  Json out = encodeSubagentFields(SubagentFields{value.childSessionID, value.agent, value.description});
  out["kind"] = "subagent";
  out["parentSessionID"] = value.parentSessionID;
  put(out, "outstanding", value.outstanding);
  put(out, "afterSeq", value.afterSeq);
  return out;
}

jr::Recovery Codec<jr::Recovery>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string kind = fields.required<std::string>("kind");
  if (kind == "codemode") return decodeCodeModeFields(fields);
  if (kind == "shell") return decodeShellFields(fields);
  if (kind == "image") return decodeImageFields(fields);
  if (kind == "video") {
    jr::VideoRecovery out;
    out.sessionID = requireSessionID(fields, "sessionID");
    out.path = fields.required<std::string>("path");
    out.videoID = fields.required<std::string>("videoID");
    if (!generate::isValidVideoID(out.videoID)) fields.fail("videoID", "expected a video id");
    out.target = fields.optional<jr::Target>("target");
    return out;
  }
  if (kind == "subagent") {
    auto subagent = decodeSubagentFields(fields);
    jr::SubagentRecovery out;
    out.childSessionID = std::move(subagent.childSessionID);
    out.agent = std::move(subagent.agent);
    out.description = std::move(subagent.description);
    out.parentSessionID = requireSessionID(fields, "parentSessionID");
    out.outstanding = fields.optional<std::vector<jr::OutstandingItem>>("outstanding");
    out.afterSeq = fields.optional<double>("afterSeq");
    return out;
  }
  fields.fail("kind", "unknown recovery kind");
}

Json Codec<jr::Recovery>::encode(const jr::Recovery &value) {
  return std::visit([](const auto &item) { return encodeValue<std::decay_t<decltype(item)>>(item); }, value);
}

}  // namespace lazycode::schema
