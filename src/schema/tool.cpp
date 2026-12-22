#include "schema/tool.hpp"

namespace lazycode::schema::tool {

std::string_view toString(FreeformFormat format) {
  switch (format) {
    case FreeformFormat::text: return "text";
    case FreeformFormat::regex: return "regex";
    case FreeformFormat::lark: return "lark";
  }
  return "text";
}

}  // namespace lazycode::schema::tool

namespace lazycode::schema {
namespace tool_ns = tool;

tool_ns::FreeformFormat Codec<tool_ns::FreeformFormat>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "text") return tool_ns::FreeformFormat::text;
  if (text == "regex") return tool_ns::FreeformFormat::regex;
  if (text == "lark") return tool_ns::FreeformFormat::lark;
  detail::mismatch("a freeform format", value);
}

Json Codec<tool_ns::FreeformFormat>::encode(tool_ns::FreeformFormat value) {
  return std::string(tool_ns::toString(value));
}

tool_ns::TextContent Codec<tool_ns::TextContent>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "text") fields.fail("type", "expected text");
  return tool_ns::TextContent{fields.required<std::string>("text")};
}

Json Codec<tool_ns::TextContent>::encode(const tool_ns::TextContent &value) {
  Json out = Json::object();
  out["type"] = "text";
  put(out, "text", value.text);
  return out;
}

tool_ns::FileContent Codec<tool_ns::FileContent>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "file") fields.fail("type", "expected file");
  tool_ns::FileContent out;
  out.uri = fields.required<std::string>("uri");
  out.mime = fields.required<std::string>("mime");
  out.name = fields.optional<std::string>("name");
  return out;
}

Json Codec<tool_ns::FileContent>::encode(const tool_ns::FileContent &value) {
  Json out = Json::object();
  out["type"] = "file";
  put(out, "uri", value.uri);
  put(out, "mime", value.mime);
  put(out, "name", value.name);
  return out;
}

tool_ns::Content Codec<tool_ns::Content>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "text") return decodeValue<tool_ns::TextContent>(value);
  if (type == "file") return decodeValue<tool_ns::FileContent>(value);
  fields.fail("type", "unknown content type");
}

Json Codec<tool_ns::Content>::encode(const tool_ns::Content &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

}  // namespace lazycode::schema
