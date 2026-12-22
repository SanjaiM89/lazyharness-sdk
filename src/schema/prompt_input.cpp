#include "schema/prompt_input.hpp"

namespace lazycode::schema {
namespace pi = prompt_input;

pi::FileAttachment Codec<pi::FileAttachment>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pi::FileAttachment out;
  out.uri = fields.required<std::string>("uri");
  out.source = fields.optional<prompt::FileSource>("source");
  out.name = fields.optional<std::string>("name");
  out.description = fields.optional<std::string>("description");
  out.mention = fields.optional<prompt::PromptMention>("mention");
  return out;
}

Json Codec<pi::FileAttachment>::encode(const pi::FileAttachment &value) {
  Json out = Json::object();
  out["uri"] = value.uri;
  put(out, "source", value.source);
  put(out, "name", value.name);
  put(out, "description", value.description);
  put(out, "mention", value.mention);
  return out;
}

pi::SkillAttachment Codec<pi::SkillAttachment>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pi::SkillAttachment out;
  out.id = fields.required<std::string>("id");
  out.mention = fields.optional<prompt::PromptMention>("mention");
  return out;
}

Json Codec<pi::SkillAttachment>::encode(const pi::SkillAttachment &value) {
  Json out = Json::object();
  out["id"] = value.id;
  put(out, "mention", value.mention);
  return out;
}

pi::Prompt Codec<pi::Prompt>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pi::Prompt out;
  out.text = fields.required<std::string>("text");
  out.files = fields.optional<std::vector<pi::FileAttachment>>("files");
  out.agents = fields.optional<std::vector<prompt::AgentAttachment>>("agents");
  out.skills = fields.optional<std::vector<pi::SkillAttachment>>("skills");
  return out;
}

Json Codec<pi::Prompt>::encode(const pi::Prompt &value) {
  Json out = Json::object();
  out["text"] = value.text;
  put(out, "files", value.files);
  put(out, "agents", value.agents);
  put(out, "skills", value.skills);
  return out;
}

}  // namespace lazycode::schema
