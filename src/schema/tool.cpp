#include "schema/tool.hpp"

#include <type_traits>

namespace lazycode::schema::tool {

std::string_view toString(FreeformFormat format) {
  switch (format) {
    case FreeformFormat::text: return "text";
    case FreeformFormat::regex: return "regex";
    case FreeformFormat::lark: return "lark";
  }
  return "text";
}

FreeformFormat format(const Freeform &value) {
  return std::visit(
      [](const auto &item) -> FreeformFormat {
        using Item = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<Item, FreeformText>) return FreeformFormat::text;
        if constexpr (std::is_same_v<Item, FreeformRegex>) return FreeformFormat::regex;
        return FreeformFormat::lark;
      },
      value);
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

tool_ns::Freeform Codec<tool_ns::Freeform>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  const auto field = fields.optional<std::string>("field");
  if (type == "text") return tool_ns::FreeformText{field};
  if (type == "regex") return tool_ns::FreeformRegex{fields.required<std::string>("pattern"), field};
  if (type == "lark") return tool_ns::FreeformLark{fields.required<std::string>("grammar"), field};
  fields.fail("type", "expected text, regex or lark");
}

Json Codec<tool_ns::Freeform>::encode(const tool_ns::Freeform &value) {
  return std::visit(
      [](const auto &item) {
        using Item = std::decay_t<decltype(item)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<Item, tool_ns::FreeformText>) {
          out["type"] = "text";
        } else if constexpr (std::is_same_v<Item, tool_ns::FreeformRegex>) {
          out["type"] = "regex";
          out["pattern"] = item.pattern;
        } else {
          out["type"] = "lark";
          out["grammar"] = item.grammar;
        }
        put(out, "field", item.field);
        return out;
      },
      value);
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

tool_ns::RegistrationError Codec<tool_ns::RegistrationError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != tool_ns::RegistrationError::type) {
    fields.fail("_tag", "expected Tool.RegistrationError");
  }
  tool_ns::RegistrationError out;
  out.name = fields.required<std::string>("name");
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<tool_ns::RegistrationError>::encode(const tool_ns::RegistrationError &value) {
  Json out = Json::object();
  out["_tag"] = tool_ns::RegistrationError::type;
  put(out, "name", value.name);
  put(out, "message", value.message);
  return out;
}

tool_ns::Error Codec<tool_ns::Error>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != tool_ns::Error::type) fields.fail("_tag", "expected Tool.Error");
  tool_ns::Error out;
  out.message = fields.required<std::string>("message");
  // A defect may be any value, including null.
  if (fields.has("error")) out.error = fields.value()["error"];
  out.metadata = fields.optional<tool_ns::Metadata>("metadata");
  return out;
}

Json Codec<tool_ns::Error>::encode(const tool_ns::Error &value) {
  Json out = Json::object();
  out["_tag"] = tool_ns::Error::type;
  put(out, "message", value.message);
  if (value.error) out["error"] = *value.error;
  put(out, "metadata", value.metadata);
  return out;
}

}  // namespace lazycode::schema
