#include "schema/prompt.hpp"

namespace lazycode::schema::prompt {

bool isValidBase64(std::string_view value) {
  if (value.size() % 4 != 0) return false;
  size_t padding = 0;
  for (const char letter : value) {
    const bool alphabet = (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z') ||
                          (letter >= '0' && letter <= '9') || letter == '+' || letter == '/';
    if (letter == '=') {
      padding++;
      if (padding > 2) return false;
    } else {
      if (padding > 0) return false;
      if (!alphabet) return false;
    }
  }
  return true;
}

bool isValidMediaRef(std::string_view value) {
  if (!value.starts_with("media:") || value.size() != 6 + 64) return false;
  for (size_t index = 6; index < value.size(); index++) {
    const char letter = value[index];
    if (!((letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f'))) return false;
  }
  return true;
}

}  // namespace lazycode::schema::prompt

namespace lazycode::schema {
namespace pr = prompt;

pr::PromptMention Codec<pr::PromptMention>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pr::PromptMention out;
  out.start = fields.required<double>("start");
  out.end = fields.required<double>("end");
  out.text = fields.required<std::string>("text");
  return out;
}

Json Codec<pr::PromptMention>::encode(const pr::PromptMention &value) {
  return Json{{"start", value.start}, {"end", value.end}, {"text", value.text}};
}

pr::FileSource Codec<pr::FileSource>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "inline") return pr::InlineSource{};
  if (type == "uri") {
    pr::UriSource out;
    out.uri = fields.required<std::string>("uri");
    return out;
  }
  fields.fail("type", "unknown file source");
}

Json Codec<pr::FileSource>::encode(const pr::FileSource &value) {
  return std::visit(
      [](const auto &source) {
        using T = std::decay_t<decltype(source)>;
        if constexpr (std::is_same_v<T, pr::InlineSource>) return Json{{"type", "inline"}};
        else return Json{{"type", "uri"}, {"uri", source.uri}};
      },
      value);
}

pr::FileAttachment Codec<pr::FileAttachment>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pr::FileAttachment out;
  out.data = fields.required<std::string>("data");
  if (!pr::isValidBase64(out.data)) fields.fail("data", "expected standard base64");
  out.mime = fields.required<std::string>("mime");
  out.source = fields.required<pr::FileSource>("source");
  out.name = fields.optional<std::string>("name");
  out.description = fields.optional<std::string>("description");
  out.mention = fields.optional<pr::PromptMention>("mention");
  return out;
}

Json Codec<pr::FileAttachment>::encode(const pr::FileAttachment &value) {
  Json out = Json::object();
  out["data"] = value.data;
  out["mime"] = value.mime;
  out["source"] = encodeValue(value.source);
  put(out, "name", value.name);
  put(out, "description", value.description);
  put(out, "mention", value.mention);
  return out;
}

pr::MediaFileAttachment Codec<pr::MediaFileAttachment>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pr::MediaFileAttachment out;
  out.mime = fields.required<std::string>("mime");
  out.source = fields.required<pr::FileSource>("source");
  out.name = fields.optional<std::string>("name");
  out.description = fields.optional<std::string>("description");
  out.mention = fields.optional<pr::PromptMention>("mention");
  out.uri = fields.required<std::string>("uri");
  if (!pr::isValidMediaRef(out.uri)) fields.fail("uri", "expected a media: reference");
  out.bytes = fields.optional<int64_t>("bytes");
  out.width = fields.optional<int64_t>("width");
  out.height = fields.optional<int64_t>("height");
  return out;
}

Json Codec<pr::MediaFileAttachment>::encode(const pr::MediaFileAttachment &value) {
  Json out = Json::object();
  out["mime"] = value.mime;
  out["source"] = encodeValue(value.source);
  put(out, "name", value.name);
  put(out, "description", value.description);
  put(out, "mention", value.mention);
  out["uri"] = value.uri;
  put(out, "bytes", value.bytes);
  put(out, "width", value.width);
  put(out, "height", value.height);
  return out;
}

pr::AgentAttachment Codec<pr::AgentAttachment>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pr::AgentAttachment out;
  out.name = fields.required<std::string>("name");
  out.mention = fields.optional<pr::PromptMention>("mention");
  return out;
}

Json Codec<pr::AgentAttachment>::encode(const pr::AgentAttachment &value) {
  Json out = Json::object();
  out["name"] = value.name;
  put(out, "mention", value.mention);
  return out;
}

pr::SkillAttachment Codec<pr::SkillAttachment>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pr::SkillAttachment out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.text = fields.optional<std::string>("text");
  out.mention = fields.optional<pr::PromptMention>("mention");
  return out;
}

Json Codec<pr::SkillAttachment>::encode(const pr::SkillAttachment &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["name"] = value.name;
  put(out, "text", value.text);
  put(out, "mention", value.mention);
  return out;
}

pr::Prompt Codec<pr::Prompt>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pr::Prompt out;
  out.text = fields.required<std::string>("text");
  out.files = fields.optional<std::vector<pr::FileAttachment>>("files");
  out.agents = fields.optional<std::vector<pr::AgentAttachment>>("agents");
  out.skills = fields.optional<std::vector<pr::SkillAttachment>>("skills");
  return out;
}

Json Codec<pr::Prompt>::encode(const pr::Prompt &value) {
  Json out = Json::object();
  out["text"] = value.text;
  put(out, "files", value.files);
  put(out, "agents", value.agents);
  put(out, "skills", value.skills);
  return out;
}

}  // namespace lazycode::schema
