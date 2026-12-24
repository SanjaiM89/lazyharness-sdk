#include "ai/schema/tools.hpp"

#include <type_traits>
#include <utility>

namespace lazycode::ai::schema {

std::string_view tag(const ToolResultValue &value) {
  return std::visit(
      [](const auto &item) -> std::string_view {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, ToolResultJson>) return "json";
        else if constexpr (std::is_same_v<T, ToolResultText>) return "text";
        else if constexpr (std::is_same_v<T, ToolResultError>) return "error";
        else return "content";
      },
      value);
}

bool isToolResultValue(const Json &value) {
  return lazycode::schema::decode<ToolResultValue>(value).hasValue();
}

ToolResultValue makeToolResultValue(const Json &value, std::optional<std::string> type) {
  if (isToolResultValue(value)) return *lazycode::schema::decode<ToolResultValue>(value);
  if (!type) return defaultToolResultValue(value);
  if (*type == "content") {
    ToolResultContent content;
    if (value.is_array()) {
      auto decoded = lazycode::schema::decode<std::vector<lazycode::schema::tool::Content>>(value);
      if (decoded) content.value = std::move(decoded.value());
    }
    return content;
  }
  if (*type == "text") return ToolResultText{value};
  if (*type == "error") return ToolResultError{value};
  return ToolResultJson{value};
}

ToolDefinition make(const ToolDefinition &input) { return input; }
ToolDefinition make(const ToolDefinitionInput &input) { return ToolDefinition{input}; }

ToolDefinition makeToolDefinition(const ToolDefinitionInput &input) { return make(input); }

std::optional<std::string> freeformField(const JsonSchema &schema, const std::optional<Freeform> &freeform) {
  const Json properties = schema.is_object() && schema.contains("properties") && schema["properties"].is_object()
                              ? schema["properties"]
                              : Json::object();
  const std::optional<std::string> wanted =
      freeform ? std::visit([](const auto &item) { return item.field; }, *freeform) : std::nullopt;
  if (!wanted && properties.size() != 1) return std::nullopt;
  for (const auto &[name, property] : properties.items()) {
    if ((wanted.value_or(name)) != name) continue;
    if (!property.is_object() || !property.contains("type") || property["type"] != "string") return std::nullopt;
    if (!schema.contains("required") || !schema["required"].is_array()) return std::nullopt;
    for (const auto &required : schema["required"]) {
      if (required.is_string() && required.get<std::string>() == name) return name;
    }
    return std::nullopt;
  }
  return std::nullopt;
}

ToolNamespace makeToolNamespace(const ToolNamespaceInput &input) {
  ToolNamespace out;
  out.name = input.name;
  out.description = input.description;
  out.tools = input.tools;
  return out;
}

std::string_view tag(const ToolEntry &entry) {
  if (std::holds_alternative<ToolDefinition>(entry)) return "tool";
  return "namespace";
}

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

using lazycode::ai::schema::ToolDefinition;
using lazycode::ai::schema::ToolEntry;
using lazycode::ai::schema::ToolNamespace;
using lazycode::ai::schema::ToolResultContent;
using lazycode::ai::schema::ToolResultError;
using lazycode::ai::schema::ToolResultJson;
using lazycode::ai::schema::ToolResultText;
using lazycode::ai::schema::ToolResultValue;

namespace {

std::optional<Json> extraFields(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  Json extra = Json::object();
  for (const auto &[key, item] : value.items()) {
    if (key == "type" || key == "value") continue;
    extra[key] = item;
  }
  if (extra.empty()) return std::nullopt;
  return extra;
}

void putExtra(Json &out, const std::optional<Json> &extra) {
  if (!extra || !extra->is_object()) return;
  for (const auto &[key, item] : extra->items()) {
    if (!out.contains(key)) out[key] = item;
  }
}

}  // namespace

ToolResultValue Codec<ToolResultValue>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  auto extra = extraFields(value);
  if (type == "json") return ToolResultJson{fields.required<Json>("value"), std::move(extra)};
  if (type == "text") return ToolResultText{fields.required<Json>("value"), std::move(extra)};
  if (type == "error") return ToolResultError{fields.required<Json>("value"), std::move(extra)};
  if (type == "content") {
    return ToolResultContent{fields.required<std::vector<lazycode::schema::tool::Content>>("value"),
                             std::move(extra)};
  }
  fields.fail("type", "expected json, text, error or content");
}

Json Codec<ToolResultValue>::encode(const ToolResultValue &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, ToolResultJson>) {
          out["type"] = "json";
          out["value"] = item.value;
        } else if constexpr (std::is_same_v<T, ToolResultText>) {
          out["type"] = "text";
          out["value"] = item.value;
        } else if constexpr (std::is_same_v<T, ToolResultError>) {
          out["type"] = "error";
          out["value"] = item.value;
        } else {
          out["type"] = "content";
          out["value"] = encodeValue(item.value);
        }
        putExtra(out, item.extra);
        return out;
      },
      value);
}

ToolDefinition Codec<ToolDefinition>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "tool") fields.fail("type", "expected tool");
  ToolDefinition out;
  out.name = fields.required<std::string>("name");
  out.description = fields.required<std::string>("description");
  out.inputSchema = fields.required<Json>("inputSchema");
  out.outputSchema = fields.optional<Json>("outputSchema");
  out.freeform = fields.optional<lazycode::schema::tool::Freeform>("freeform");
  out.cache = fields.optional<lazycode::ai::schema::CacheHint>("cache");
  out.native = fields.optional<Json>("native");
  out.async = fields.optional<bool>("async");
  return out;
}

Json Codec<ToolDefinition>::encode(const ToolDefinition &value) {
  Json out = Json::object();
  out["type"] = "tool";
  put(out, "name", value.name);
  put(out, "description", value.description);
  put(out, "inputSchema", value.inputSchema);
  put(out, "outputSchema", value.outputSchema);
  put(out, "freeform", value.freeform);
  put(out, "cache", value.cache);
  put(out, "native", value.native);
  put(out, "async", value.async);
  return out;
}

ToolNamespace Codec<ToolNamespace>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "namespace") fields.fail("type", "expected namespace");
  ToolNamespace out;
  out.name = fields.required<std::string>("name");
  out.description = fields.optional<std::string>("description");
  out.tools = fields.required<std::vector<ToolEntry>>("tools");
  return out;
}

Json Codec<ToolNamespace>::encode(const ToolNamespace &value) {
  Json out = Json::object();
  out["type"] = "namespace";
  put(out, "name", value.name);
  put(out, "description", value.description);
  out["tools"] = encodeValue(value.tools);
  return out;
}

ToolEntry Codec<ToolEntry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "tool") return decodeValue<ToolDefinition>(value);
  if (type == "namespace") return std::make_shared<ToolNamespace>(decodeValue<ToolNamespace>(value));
  fields.fail("type", "expected tool or namespace");
}

Json Codec<ToolEntry>::encode(const ToolEntry &value) {
  if (const auto *definition = std::get_if<ToolDefinition>(&value)) return encodeValue(*definition);
  return encodeValue(*std::get<std::shared_ptr<ToolNamespace>>(value));
}

}  // namespace lazycode::schema
