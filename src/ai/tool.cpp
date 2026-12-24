#include "ai/tool.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <regex>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace lazycode::ai::tool {
namespace {

using lazycode::schema::DecodeError;
using lazycode::schema::Issue;

struct Segment {
  bool index = false;
  std::size_t position = 0;
  std::string key;
};

std::string atPath(const std::vector<Segment> &path) {
  if (path.empty()) return "";
  std::string out = "\n  at ";
  for (const auto &segment : path) {
    if (segment.index) {
      out += "[" + std::to_string(segment.position) + "]";
    } else {
      out += "[" + Json(segment.key).dump() + "]";
    }
  }
  return out;
}

DecodeResult fail(const std::vector<Segment> &path, const std::string &message) {
  Issue issue;
  issue.message = message + atPath(path);
  return DecodeResult::err(DecodeError{{std::move(issue)}});
}

std::vector<Segment> child(std::vector<Segment> path, std::string key) {
  path.push_back(Segment{false, 0, std::move(key)});
  return path;
}

std::vector<Segment> child(std::vector<Segment> path, std::size_t index) {
  path.push_back(Segment{true, index, {}});
  return path;
}

bool isInteger(const Json &value) {
  if (value.is_number_integer() || value.is_number_unsigned()) return true;
  if (!value.is_number_float()) return false;
  const double number = value.get<double>();
  return std::isfinite(number) && number == std::floor(number);
}

bool matchesType(const std::string &type, const Json &value) {
  if (type == "null") return value.is_null();
  if (type == "boolean") return value.is_boolean();
  if (type == "object") return value.is_object();
  if (type == "array") return value.is_array();
  if (type == "string") return value.is_string();
  if (type == "number") return value.is_number();
  if (type == "integer") return isInteger(value);
  return true;
}

std::string typeName(const Json &value) {
  if (value.is_null()) return "null";
  if (value.is_boolean()) return "boolean";
  if (value.is_object()) return "object";
  if (value.is_array()) return "array";
  if (value.is_string()) return "string";
  if (isInteger(value)) return "integer";
  if (value.is_number()) return "number";
  return "unknown";
}

std::optional<std::string> resolveRef(const Json &root, const std::string &ref) {
  if (ref.size() < 2 || ref[0] != '#' || ref[1] != '/') return std::nullopt;
  std::string result;
  const Json *current = &root;
  std::size_t start = 2;
  while (start <= ref.size()) {
    const std::size_t slash = ref.find('/', start);
    std::string part = ref.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    std::string decoded;
    for (std::size_t index = 0; index < part.size(); ++index) {
      if (part[index] == '~' && index + 1 < part.size() && part[index + 1] == '1') {
        decoded += '/';
        ++index;
      } else if (part[index] == '~' && index + 1 < part.size() && part[index + 1] == '0') {
        decoded += '~';
        ++index;
      } else {
        decoded += part[index];
      }
    }
    if (!current->is_object()) return std::nullopt;
    const auto found = current->find(decoded);
    if (found == current->end()) return std::nullopt;
    current = &*found;
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return current->dump();
}

DecodeResult validateNode(const Json &schema, const Json &root, const Json &value, std::vector<Segment> &path,
                          int depth) {
  if (depth > 128) return fail(path, "Schema nesting is too deep");
  if (!schema.is_object()) return DecodeResult::ok(value);

  if (schema.contains("$ref") && schema["$ref"].is_string()) {
    const auto ref = schema["$ref"].get<std::string>();
    if (ref.rfind("#/", 0) == 0) {
      const auto pointed = resolveRef(root, ref);
      if (!pointed) return fail(path, "Unresolved schema reference: " + ref);
      return validateNode(Json::parse(*pointed), root, value, path, depth + 1);
    }
  }

  if (schema.contains("allOf") && schema["allOf"].is_array()) {
    Json current = value;
    for (const auto &branch : schema["allOf"]) {
      auto result = validateNode(branch, root, current, path, depth + 1);
      if (!result) return result;
      current = std::move(result).value();
    }
    auto remaining = schema;
    remaining.erase("allOf");
    return validateNode(remaining, root, current, path, depth + 1);
  }

  if (schema.contains("anyOf") && schema["anyOf"].is_array()) {
    bool matched = false;
    DecodeResult chosen = DecodeResult::ok(value);
    for (const auto &branch : schema["anyOf"]) {
      auto result = validateNode(branch, root, value, path, depth + 1);
      if (result) {
        matched = true;
        chosen = std::move(result);
        break;
      }
    }
    if (!matched) return fail(path, "Expected value to match one of the schemas");
    auto remaining = schema;
    remaining.erase("anyOf");
    return validateNode(remaining, root, chosen.value(), path, depth + 1);
  }

  if (schema.contains("oneOf") && schema["oneOf"].is_array()) {
    int matches = 0;
    DecodeResult chosen = DecodeResult::ok(value);
    for (const auto &branch : schema["oneOf"]) {
      auto result = validateNode(branch, root, value, path, depth + 1);
      if (result) {
        ++matches;
        chosen = std::move(result);
      }
    }
    if (matches != 1) return fail(path, "Expected value to match exactly one schema");
    auto remaining = schema;
    remaining.erase("oneOf");
    return validateNode(remaining, root, chosen.value(), path, depth + 1);
  }

  if (schema.contains("not")) {
    auto result = validateNode(schema["not"], root, value, path, depth + 1);
    if (result) return fail(path, "Expected value not to match schema");
  }

  if (schema.contains("const") && value != schema["const"]) {
    return fail(path, "Expected " + schema["const"].dump());
  }
  if (schema.contains("enum") && schema["enum"].is_array()) {
    bool found = false;
    for (const auto &item : schema["enum"]) {
      if (item == value) {
        found = true;
        break;
      }
    }
    if (!found) return fail(path, "Expected one of " + schema["enum"].dump());
  }

  if (schema.contains("type")) {
    const Json &type = schema["type"];
    bool matched = false;
    std::string expected;
    if (type.is_string()) {
      expected = type.get<std::string>();
      matched = matchesType(expected, value);
    } else if (type.is_array()) {
      for (const auto &item : type) {
        if (!item.is_string()) continue;
        const std::string candidate = item.get<std::string>();
        if (!expected.empty()) expected += " or ";
        expected += candidate;
        if (matchesType(candidate, value)) {
          matched = true;
          break;
        }
      }
    }
    if (!matched) return fail(path, "Expected " + (expected.empty() ? std::string("matching type") : expected));
  }

  if (value.is_object()) {
    Json out = value;
    const Json *properties = schema.contains("properties") && schema["properties"].is_object()
                                 ? &schema["properties"]
                                 : nullptr;
    if (properties != nullptr) {
      for (const auto &[key, property] : properties->items()) {
        auto childPath = child(path, key);
        const auto found = out.find(key);
        if (found == out.end()) {
          if (property.is_object() && property.contains("default")) out[key] = property["default"];
          continue;
        }
        auto result = validateNode(property, root, *found, childPath, depth + 1);
        if (!result) return result;
        out[key] = std::move(result).value();
      }
    }
    if (schema.contains("required") && schema["required"].is_array()) {
      for (const auto &keyValue : schema["required"]) {
        if (!keyValue.is_string()) continue;
        const std::string key = keyValue.get<std::string>();
        if (!out.contains(key)) return fail(child(path, key), "Missing key");
      }
    }
    if (schema.contains("additionalProperties")) {
      const Json &additional = schema["additionalProperties"];
      std::vector<std::string> unknown;
      for (const auto &[key, item] : out.items()) {
        if (properties != nullptr && properties->contains(key)) continue;
        unknown.push_back(key);
      }
      for (const auto &key : unknown) {
        if (additional.is_boolean() && !additional.get<bool>()) {
          return fail(child(path, key), "Unexpected key");
        }
        if (additional.is_object()) {
          auto childPath = child(path, key);
          auto result = validateNode(additional, root, out[key], childPath, depth + 1);
          if (!result) return result;
          out[key] = std::move(result).value();
        }
      }
    }
    if (schema.contains("minProperties") && schema["minProperties"].is_number_unsigned()) {
      if (out.size() < schema["minProperties"].get<std::size_t>()) return fail(path, "Expected at least the minimum number of properties");
    }
    if (schema.contains("maxProperties") && schema["maxProperties"].is_number_unsigned()) {
      if (out.size() > schema["maxProperties"].get<std::size_t>()) return fail(path, "Expected at most the maximum number of properties");
    }
    if (schema.contains("dependentRequired") && schema["dependentRequired"].is_object()) {
      for (const auto &[key, required] : schema["dependentRequired"].items()) {
        if (!out.contains(key) || !required.is_array()) continue;
        for (const auto &entry : required) {
          if (!entry.is_string()) continue;
          const std::string name = entry.get<std::string>();
          if (!out.contains(name)) return fail(child(path, name), "Missing key");
        }
      }
    }
    return DecodeResult::ok(std::move(out));
  }

  if (value.is_array()) {
    Json out = value;
    if (schema.contains("minItems") && schema["minItems"].is_number_unsigned()) {
      if (out.size() < schema["minItems"].get<std::size_t>()) return fail(path, "Expected at least the minimum number of items");
    }
    if (schema.contains("maxItems") && schema["maxItems"].is_number_unsigned()) {
      if (out.size() > schema["maxItems"].get<std::size_t>()) return fail(path, "Expected at most the maximum number of items");
    }
    std::size_t covered = 0;
    if (schema.contains("prefixItems") && schema["prefixItems"].is_array()) {
      const auto &prefix = schema["prefixItems"];
      for (std::size_t index = 0; index < prefix.size() && index < out.size(); ++index) {
        auto childPath = child(path, index);
        auto result = validateNode(prefix[index], root, out[index], childPath, depth + 1);
        if (!result) return result;
        out[index] = std::move(result).value();
      }
      covered = std::min(prefix.size(), out.size());
    }
    if (schema.contains("items")) {
      const Json &items = schema["items"];
      if (items.is_array()) {
        for (std::size_t index = 0; index < items.size() && index < out.size(); ++index) {
          auto childPath = child(path, index);
          auto result = validateNode(items[index], root, out[index], childPath, depth + 1);
          if (!result) return result;
          out[index] = std::move(result).value();
        }
        if (schema.contains("additionalItems") && schema["additionalItems"].is_boolean() &&
            !schema["additionalItems"].get<bool>() && out.size() > items.size()) {
          return fail(child(path, items.size()), "Unexpected item");
        }
        return DecodeResult::ok(std::move(out));
      }
      for (std::size_t index = covered; index < out.size(); ++index) {
        auto childPath = child(path, index);
        auto result = validateNode(items, root, out[index], childPath, depth + 1);
        if (!result) return result;
        out[index] = std::move(result).value();
      }
    }
    return DecodeResult::ok(std::move(out));
  }

  if (value.is_string()) {
    const auto &text = value.get_ref<const std::string &>();
    if (schema.contains("minLength") && schema["minLength"].is_number_unsigned()) {
      if (text.size() < schema["minLength"].get<std::size_t>()) return fail(path, "Expected at least the minimum length");
    }
    if (schema.contains("maxLength") && schema["maxLength"].is_number_unsigned()) {
      if (text.size() > schema["maxLength"].get<std::size_t>()) return fail(path, "Expected at most the maximum length");
    }
    if (schema.contains("pattern") && schema["pattern"].is_string()) {
      try {
        const std::regex pattern(schema["pattern"].get<std::string>());
        if (!std::regex_search(text, pattern)) return fail(path, "Expected string to match pattern");
      } catch (const std::regex_error &) {
        return fail(path, "Invalid pattern");
      }
    }
    if (schema.contains("format") && schema["format"].is_string()) {
      const std::string format = schema["format"].get<std::string>();
      if (format == "uuid") {
        static const std::regex uuid(
            "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$");
        if (!std::regex_match(text, uuid)) return fail(path, "Expected uuid");
      }
    }
  }

  if (value.is_number()) {
    const double number = value.get<double>();
    if (schema.contains("minimum") && schema["minimum"].is_number() && number < schema["minimum"].get<double>()) {
      return fail(path, "Expected number to be at least the minimum");
    }
    if (schema.contains("maximum") && schema["maximum"].is_number() && number > schema["maximum"].get<double>()) {
      return fail(path, "Expected number to be at most the maximum");
    }
    if (schema.contains("exclusiveMinimum") && schema["exclusiveMinimum"].is_number() &&
        number <= schema["exclusiveMinimum"].get<double>()) {
      return fail(path, "Expected number to be greater than the minimum");
    }
    if (schema.contains("exclusiveMaximum") && schema["exclusiveMaximum"].is_number() &&
        number >= schema["exclusiveMaximum"].get<double>()) {
      return fail(path, "Expected number to be less than the maximum");
    }
    if (schema.contains("multipleOf") && schema["multipleOf"].is_number()) {
      const double multiple = schema["multipleOf"].get<double>();
      if (multiple != 0) {
        const double quotient = number / multiple;
        if (std::abs(quotient - std::round(quotient)) > 1e-9) return fail(path, "Expected a multiple of the given number");
      }
    }
  }

  (void)typeName(value);
  return DecodeResult::ok(value);
}

}  // namespace

DecodeResult validateSchema(const Json &schema, const Json &value) {
  std::vector<Segment> path;
  return validateNode(schema, schema, value, path, 0);
}

namespace {

CompiledTool compile(const Config &config) {
  CompiledTool compiled;
  if (config.freeform) {
    if (!schema::freeformField(config.input, config.freeform)) {
      const auto field = std::visit([](const auto &item) { return item.field; }, *config.freeform);
      throw std::invalid_argument(field ? "A freeform tool's `" + *field + "` parameter must be a required string"
                                        : "A freeform tool needs exactly one parameter, a required string");
    }
  }

  schema::ToolDefinition definition;
  definition.name = config.name;
  definition.description = config.description;
  definition.inputSchema = config.input;
  definition.outputSchema = config.output;
  definition.freeform = config.freeform;
  definition.async = config.async;
  compiled.definition = std::move(definition);

  if (!config.typed) {
    compiled.decode = [](const Json &value) { return DecodeResult::ok(value); };
    compiled.encode = [](const Json &value) { return DecodeResult::ok(value); };
    compiled.legacyResult = !config.toModelOutput;
    return compiled;
  }

  if (config.decodeInput) {
    compiled.decode = config.decodeInput;
  } else {
    const Json inputSchema = config.input;
    compiled.decode = [inputSchema](const Json &value) { return validateSchema(inputSchema, value); };
  }

  if (config.encodeOutput) {
    compiled.encode = config.encodeOutput;
  } else if (config.output) {
    const Json outputSchema = *config.output;
    compiled.encode = [outputSchema](const Json &value) { return validateSchema(outputSchema, value); };
  } else {
    compiled.encode = [](const Json &value) { return DecodeResult::ok(value); };
  }
  compiled.legacyResult = false;
  return compiled;
}

}  // namespace

Tool build(const Config &config) {
  Tool out;
  out.name = config.name;
  out.description = config.description;
  out.inputSchema = config.input;
  out.outputSchema = config.output;
  out.freeform = config.freeform;
  out.async = config.async;
  out.execute = config.execute;
  out.toModelOutput = config.toModelOutput;
  out.compiled = std::make_shared<CompiledTool>(compile(config));
  return out;
}

const CompiledTool &compiled(const Tool &tool) {
  if (!tool.compiled) throw std::logic_error("Tool was not built with ai::tool::build");
  return *tool.compiled;
}

schema::ToolDefinition definition(const Tool &tool) { return compiled(tool).definition; }

std::vector<schema::ToolDefinition> toDefinitions(const std::vector<Tool> &tools) {
  std::vector<schema::ToolDefinition> out;
  out.reserve(tools.size());
  for (const auto &item : tools) out.push_back(definition(item));
  return out;
}

schema::ToolResultValue project(const Tool &tool, const Json &input, const std::string &id, const Json &output) {
  if (tool.toModelOutput) {
    const auto content = tool.toModelOutput(ModelOutputInput{id, input, output});
    if (content) {
      if (content->size() == 1) {
        if (const auto *text = std::get_if<lazycode::schema::tool::TextContent>(&(*content)[0])) {
          return schema::ToolResultText{Json(text->text)};
        }
      }
      return schema::ToolResultContent{*content};
    }
  }
  return schema::defaultToolResultValue(output);
}

}  // namespace lazycode::ai::tool
