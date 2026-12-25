#include "schema/session_stored.hpp"

#include <type_traits>

namespace lazycode::schema::session_stored {

bool isValidRef(std::string_view value) { return prompt::isValidMediaRef(value); }

std::string refHash(std::string_view value) {
  if (value.size() <= 6) return {};
  return std::string(value.substr(6));
}

std::string ref(std::string_view hash) {
  std::string out = "media:";
  out.append(hash);
  return out;
}

}  // namespace lazycode::schema::session_stored

namespace lazycode::schema {
namespace stored = session_stored;

stored::FileRef Codec<stored::FileRef>::decode(const Json &value) {
  ObjectDecoder fields(value);
  stored::FileRef out;
  out.mime = fields.required<std::string>("mime");
  out.source = fields.required<prompt::FileSource>("source");
  out.name = fields.optional<std::string>("name");
  out.description = fields.optional<std::string>("description");
  out.mention = fields.optional<prompt::PromptMention>("mention");
  out.uri = fields.required<std::string>("uri");
  if (!stored::isValidRef(out.uri)) fields.fail("uri", "expected a media: reference");
  return out;
}

Json Codec<stored::FileRef>::encode(const stored::FileRef &value) {
  Json out = Json::object();
  out["mime"] = value.mime;
  out["source"] = encodeValue(value.source);
  put(out, "name", value.name);
  put(out, "description", value.description);
  put(out, "mention", value.mention);
  out["uri"] = value.uri;
  return out;
}

stored::File Codec<stored::File>::decode(const Json &value) {
  try {
    return decodeValue<prompt::FileAttachment>(value);
  } catch (const DecodeFailure &) {
  }
  return decodeValue<stored::FileRef>(value);
}

Json Codec<stored::File>::encode(const stored::File &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

stored::ToolFileRef Codec<stored::ToolFileRef>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "file") fields.fail("type", "expected file");
  stored::ToolFileRef out;
  out.uri = fields.required<std::string>("uri");
  if (!stored::isValidRef(out.uri)) fields.fail("uri", "expected a media: reference");
  out.mime = fields.required<std::string>("mime");
  out.name = fields.optional<std::string>("name");
  return out;
}

Json Codec<stored::ToolFileRef>::encode(const stored::ToolFileRef &value) {
  Json out = Json::object();
  out["type"] = "file";
  out["uri"] = value.uri;
  out["mime"] = value.mime;
  put(out, "name", value.name);
  return out;
}

stored::UserPayload Codec<stored::UserPayload>::decode(const Json &value) {
  ObjectDecoder fields(value);
  stored::UserPayload out;
  out.text = fields.required<std::string>("text");
  out.files = fields.optional<std::vector<stored::File>>("files");
  out.agents = fields.optional<std::vector<prompt::AgentAttachment>>("agents");
  out.skills = fields.optional<std::vector<prompt::SkillAttachment>>("skills");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  return out;
}

Json Codec<stored::UserPayload>::encode(const stored::UserPayload &value) {
  Json out = Json::object();
  out["text"] = value.text;
  put(out, "files", value.files);
  put(out, "agents", value.agents);
  put(out, "skills", value.skills);
  put(out, "metadata", value.metadata);
  return out;
}

stored::User Codec<stored::User>::decode(const Json &value) {
  ObjectDecoder fields(value);
  stored::User out;
  out.base.id = fields.required<std::string>("id");
  if (!session_message::isValidID(out.base.id)) fields.fail("id", "expected a msg_ message id");
  out.base.metadata = fields.optional<session_message::Metadata>("metadata");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  ObjectDecoder timeFields(fields.value().at("time"));
  out.base.time.created = timeFields.required<double>("created");
  if (fields.required<std::string>("type") != "user") fields.fail("type", "expected user");
  out.text = fields.required<std::string>("text");
  out.files = fields.optional<std::vector<stored::File>>("files");
  out.agents = fields.optional<std::vector<prompt::AgentAttachment>>("agents");
  out.skills = fields.optional<std::vector<prompt::SkillAttachment>>("skills");
  return out;
}

Json Codec<stored::User>::encode(const stored::User &value) {
  Json out = Json::object();
  out["id"] = value.base.id;
  put(out, "metadata", value.base.metadata);
  out["time"] = Json{{"created", value.base.time.created}};
  out["type"] = "user";
  out["text"] = value.text;
  put(out, "files", value.files);
  put(out, "agents", value.agents);
  put(out, "skills", value.skills);
  return out;
}

}  // namespace lazycode::schema
