#include "schema/tool_input_repair.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <utf8proc.h>

#include "util/canonical_json.hpp"
#include "util/record.hpp"

namespace lazycode::schema::tool_input_repair {

namespace {

constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;

const Json *member(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

bool hasKey(const Json &object, const char *key) { return member(object, key) != nullptr; }

bool stringMemberEquals(const Json &object, const char *key, const char *expected) {
  const Json *value = member(object, key);
  return value && value->is_string() && value->get<std::string>() == expected;
}

bool isNullLiteral(const Json &value) { return value.is_string() && value.get<std::string>() == "null"; }

// ECMAScript String.prototype.trim / Number whitespace code points.
bool isJsSpace(utf8proc_int32_t code) {
  if (code == 0x09 || code == 0x0A || code == 0x0B || code == 0x0C || code == 0x0D || code == 0x20 ||
      code == 0xA0 || code == 0xFEFF || code == 0x2028 || code == 0x2029) {
    return true;
  }
  if (code < 0) return false;
  return utf8proc_category(code) == UTF8PROC_CATEGORY_ZS;
}

std::string trimJs(std::string_view text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end) {
    utf8proc_int32_t code = 0;
    const auto length = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t *>(text.data() + begin),
                                         static_cast<utf8proc_ssize_t>(end - begin), &code);
    if (length <= 0) break;
    if (!isJsSpace(code)) break;
    begin += static_cast<std::size_t>(length);
  }
  while (end > begin) {
    // Walk backwards to the previous UTF-8 lead byte.
    std::size_t start = end - 1;
    while (start > begin && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) --start;
    utf8proc_int32_t code = 0;
    const auto length = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t *>(text.data() + start),
                                         static_cast<utf8proc_ssize_t>(end - start), &code);
    if (length <= 0 || !isJsSpace(code)) break;
    end = start;
  }
  return std::string(text.substr(begin, end - begin));
}

double parseRadix(std::string_view text, int base, std::size_t prefix) {
  if (text.size() <= prefix) return std::numeric_limits<double>::quiet_NaN();
  double value = 0;
  for (std::size_t index = prefix; index < text.size(); ++index) {
    const char character = text[index];
    int digit = -1;
    if (character >= '0' && character <= '9') digit = character - '0';
    else if (character >= 'a' && character <= 'f') digit = character - 'a' + 10;
    else if (character >= 'A' && character <= 'F') digit = character - 'A' + 10;
    if (digit < 0 || digit >= base) return std::numeric_limits<double>::quiet_NaN();
    value = value * base + digit;
  }
  return value;
}

// Number(string) for decimal and radix spellings; non-finite values are
// rejected by the callers through Number.isFinite.
double jsNumber(const std::string &trimmed) {
  if (trimmed.empty()) return 0.0;
  if (trimmed == "Infinity" || trimmed == "+Infinity") return std::numeric_limits<double>::infinity();
  if (trimmed == "-Infinity") return -std::numeric_limits<double>::infinity();
  if (trimmed.size() > 2 && trimmed[0] == '0') {
    const char prefix = trimmed[1];
    if (prefix == 'x' || prefix == 'X') return parseRadix(trimmed, 16, 2);
    if (prefix == 'b' || prefix == 'B') return parseRadix(trimmed, 2, 2);
    if (prefix == 'o' || prefix == 'O') return parseRadix(trimmed, 8, 2);
  }
  if (trimmed.find_first_of("xXpP") != std::string::npos) return std::numeric_limits<double>::quiet_NaN();
  char *parseEnd = nullptr;
  const double parsed = std::strtod(trimmed.c_str(), &parseEnd);
  if (parseEnd != trimmed.c_str() + trimmed.size()) return std::numeric_limits<double>::quiet_NaN();
  return parsed;
}

bool isSafeInteger(double value) {
  return std::isfinite(value) && value == std::floor(value) && std::abs(value) <= MAX_SAFE_INTEGER;
}

Json jsonNumber(double value) {
  if (std::isfinite(value) && value == std::floor(value) && value >= -9223372036854775808.0 &&
      value < 9223372036854775808.0) {
    return Json(static_cast<int64_t>(value));
  }
  return Json(value);
}

bool jsonIsSafeInteger(const Json &value) {
  if (value.is_number_unsigned()) return value.get<uint64_t>() <= 9007199254740991ull;
  if (value.is_number_integer()) {
    const int64_t number = value.get<int64_t>();
    return number >= -9007199254740991LL && number <= 9007199254740991LL;
  }
  if (value.is_number_float()) return isSafeInteger(value.get<double>());
  return false;
}

bool jsonIsFiniteNumber(const Json &value) {
  if (value.is_number_unsigned() || value.is_number_integer()) return true;
  if (value.is_number_float()) return std::isfinite(value.get<double>());
  return false;
}

// JavaScript typeof for JSON values (null is "object").
std::string jsTypeof(const Json &value) {
  if (value.is_null() || value.is_object() || value.is_array()) return "object";
  if (value.is_boolean()) return "boolean";
  if (value.is_number()) return "number";
  if (value.is_string()) return "string";
  return "undefined";
}

void replaceAll(std::string &text, std::string_view from, std::string_view to) {
  if (from.empty()) return;
  std::size_t position = 0;
  while ((position = text.find(from, position)) != std::string::npos) {
    text.replace(position, from.size(), to);
    position += to.size();
  }
}

std::string jsPropertyKey(const Json &value) {
  if (value.is_string()) return value.get<std::string>();
  if (value.is_null()) return "null";
  if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
  if (value.is_number()) {
    if (value.is_number_float()) {
      const double number = value.get<double>();
      if (std::isfinite(number) && number == std::floor(number) && std::abs(number) < 1e21) {
        return std::to_string(static_cast<int64_t>(number));
      }
    }
    return util::canonicalJson(value);
  }
  if (value.is_array()) {
    std::string out;
    for (std::size_t index = 0; index < value.size(); ++index) {
      if (index > 0) out.push_back(',');
      const Json &item = value[index];
      if (item.is_null()) continue;
      if (item.is_array() || item.is_object()) {
        out += item.is_array() ? "" : "[object Object]";
        continue;
      }
      out += jsPropertyKey(item);
    }
    return out;
  }
  if (value.is_object()) return "[object Object]";
  return "";
}

struct Field {
  std::optional<Json> schema;
  bool dropsNull = false;
  bool dropsEmpty = false;
};

enum class Kind { None, Ref, Types, Union, Number, Boolean, Object, Array };

struct Node {
  Kind kind = Kind::None;
  std::string defs;
  std::string refName;
  std::vector<std::string> types;
  Json narrowed;
  Json candidate;
  bool integer = false;
  std::map<std::string, Field> fields;
  std::vector<Json> required;
  bool closed = false;
  std::optional<Json> extra;
  std::optional<std::vector<std::optional<Json>>> tuple;
  std::optional<Json> rest;
  std::optional<Json> wrap;
};

bool typeListContains(const std::vector<std::string> &types, const std::string &type) {
  return std::find(types.begin(), types.end(), type) != types.end();
}

std::vector<std::string> stringTypes(const Json &array) {
  std::vector<std::string> out;
  if (!array.is_array()) return out;
  for (const Json &entry : array) {
    if (entry.is_string()) out.push_back(entry.get<std::string>());
  }
  return out;
}

bool isLocalRef(const std::string &ref, const std::string &prefix) {
  if (ref.size() <= prefix.size() || ref.compare(0, prefix.size(), prefix) != 0) return false;
  return ref.find('/', prefix.size()) == std::string::npos;
}

Node compile(const Json &schema);

Node compileObject(const Json &schema) {
  Node node;
  node.kind = Kind::Object;
  const Json *required = member(schema, "required");
  if (required && required->is_array()) {
    for (const Json &entry : *required) node.required.push_back(entry);
  }
  const bool patterned = hasKey(schema, "patternProperties") &&
                         member(schema, "patternProperties")->is_object();
  const bool composed =
      (member(schema, "allOf") && member(schema, "allOf")->is_array()) ||
      (member(schema, "anyOf") && member(schema, "anyOf")->is_array()) ||
      (member(schema, "oneOf") && member(schema, "oneOf")->is_array());
  const Json *properties = member(schema, "properties");
  if (properties && properties->is_object()) {
    for (auto entry = properties->begin(); entry != properties->end(); ++entry) {
      const std::string key = entry.key();
      const Json &property = entry.value();
      Field field;
      if (!property.is_object()) {
        node.fields[key] = field;
        continue;
      }
      const Json *type = member(property, "type");
      const bool requiredString = std::any_of(node.required.begin(), node.required.end(), [&key](const Json &item) {
        return item.is_string() && item.get<std::string>() == key;
      });
      const bool hasKeyword =
          hasKey(property, "anyOf") || hasKey(property, "oneOf") || hasKey(property, "allOf") ||
          hasKey(property, "enum") || hasKey(property, "const") || hasKey(property, "$ref") ||
          hasKey(property, "nullable");
      field.dropsNull = !requiredString && type && type->is_string() &&
                        type->get<std::string>() != "null" && !composed && !hasKeyword;
      field.dropsEmpty = field.dropsNull && type->get<std::string>() != "object";
      field.schema = property;
      node.fields[key] = std::move(field);
    }
  }
  const Json *additional = member(schema, "additionalProperties");
  node.closed = additional && additional->is_boolean() && !additional->get<bool>() && !patterned && !composed;
  if (!patterned && additional && additional->is_object()) node.extra = *additional;
  return node;
}

Node compileArray(const Json &schema) {
  Node node;
  node.kind = Kind::Array;
  const Json *prefixItems = member(schema, "prefixItems");
  const Json *items = member(schema, "items");
  const bool prefixTuple = prefixItems && prefixItems->is_array();
  const bool itemsTuple = !prefixTuple && items && items->is_array();
  const Json *tuple = prefixTuple ? prefixItems : itemsTuple ? items : nullptr;
  const Json *rest = nullptr;
  if (tuple) {
    if (prefixTuple) rest = items;
    else rest = member(schema, "additionalItems");
  } else {
    rest = items;
  }
  if (tuple) {
    std::vector<std::optional<Json>> members;
    for (const Json &entry : *tuple) {
      const Json *chosen = &entry;
      if (entry.is_null()) chosen = rest ? rest : nullptr;
      if (chosen && chosen->is_object()) members.emplace_back(std::in_place, *chosen);
      else members.emplace_back(std::nullopt);
    }
    node.tuple = std::move(members);
  }
  if (rest && rest->is_object()) node.rest = *rest;
  if (!tuple && items && items->is_object()) node.wrap = *items;
  return node;
}

Node compile(const Json &schema) {
  Node node;
  if (!schema.is_object()) return node;

  const Json *ref = member(schema, "$ref");
  if (ref && ref->is_string()) {
    const std::string value = ref->get<std::string>();
    if (isLocalRef(value, "#/$defs/")) {
      node.kind = Kind::Ref;
      node.defs = "$defs";
    } else if (isLocalRef(value, "#/definitions/")) {
      node.kind = Kind::Ref;
      node.defs = "definitions";
    } else {
      return node;
    }
    std::string name = value.substr(value.rfind('/') + 1);
    replaceAll(name, "~1", "/");
    replaceAll(name, "~0", "~");
    node.refName = std::move(name);
    return node;
  }

  const Json *type = member(schema, "type");
  if (type && type->is_array()) {
    std::vector<Json> filtered;
    for (const Json &entry : *type) {
      if (!isNullLiteral(entry)) filtered.push_back(entry);
    }
    if (filtered.size() == 1) {
      node.kind = Kind::Types;
      node.types = stringTypes(*type);
      node.narrowed = schema;
      node.narrowed["type"] = filtered.front();
    }
    return node;
  }

  if (!type) {
    const Json *anyOf = member(schema, "anyOf");
    const Json *oneOf = member(schema, "oneOf");
    const bool anyOfArray = anyOf && anyOf->is_array();
    const bool oneOfArray = oneOf && oneOf->is_array();
    if (anyOfArray && oneOfArray) return node;
    const Json *branches = anyOfArray ? anyOf : oneOf;
    if (!branches || !branches->is_array()) return node;
    for (const Json &branch : *branches) {
      if (!branch.is_object()) return node;
    }
    std::vector<Json> candidates;
    for (const Json &branch : *branches) {
      if (!stringMemberEquals(branch, "type", "null")) candidates.push_back(branch);
    }
    if (candidates.size() != 1) return node;
    node.kind = Kind::Union;
    for (const Json &branch : *branches) {
      const Json *branchType = member(branch, "type");
      if (branchType && branchType->is_string()) node.types.push_back(branchType->get<std::string>());
    }
    node.candidate = candidates.front();
    return node;
  }

  if (!type->is_string()) return node;
  const std::string typeName = type->get<std::string>();
  if (typeName == "number" || typeName == "integer") {
    node.kind = Kind::Number;
    node.integer = typeName == "integer";
    return node;
  }
  if (typeName == "boolean") {
    node.kind = Kind::Boolean;
    return node;
  }
  if (typeName == "object") return compileObject(schema);
  if (typeName == "array") return compileArray(schema);
  return node;
}

Result repairValue(const Json &value, const Json &schema, const Json &root, int depth);

Result repairObject(const Json &value, const Node &node, const Json &root, int depth) {
  const bool fromString = value.is_string();
  Json parsed;
  if (fromString) {
    parsed = Json::parse(value.get<std::string>(), nullptr, false);
    if (parsed.is_discarded()) return Result{value, false};
  } else {
    parsed = value;
  }
  if (!util::isRecord(parsed)) return Result{value, false};

  bool closed = node.closed;
  if (closed) {
    for (const Json &key : node.required) {
      if (!parsed.contains(jsPropertyKey(key))) {
        closed = false;
        break;
      }
    }
  }

  Json result = parsed;
  bool changed = fromString;
  for (auto entry = parsed.begin(); entry != parsed.end(); ++entry) {
    const std::string key = entry.key();
    const Json &current = entry.value();
    const auto found = node.fields.find(key);
    const bool hasField = found != node.fields.end();
    const Json *schema = nullptr;
    if (hasField) {
      if (found->second.schema) schema = &*found->second.schema;
    } else if (!closed && node.extra) {
      schema = &*node.extra;
    }
    bool drop = false;
    if (hasField) {
      if (current.is_null()) drop = found->second.dropsNull;
      else drop = found->second.dropsEmpty && current.is_object() && current.empty();
    } else {
      drop = closed;
    }
    if (drop) {
      result.erase(key);
      changed = true;
      continue;
    }
    if (schema) {
      Result next = repairValue(current, *schema, root, depth + 1);
      if (next.changed) {
        result[key] = std::move(next.value);
        changed = true;
      }
    }
  }
  if (!changed) return Result{value, false};
  return Result{std::move(result), true};
}

Result repairArray(const Json &value, const Node &node, const Json &root, int depth) {
  const bool fromString = value.is_string();
  Json parsedStorage;
  const Json *parsed = &value;
  if (fromString) {
    parsedStorage = Json::parse(value.get<std::string>(), nullptr, false);
    if (!parsedStorage.is_discarded()) parsed = &parsedStorage;
  }
  if (parsed->is_array()) {
    Json result = *parsed;
    bool changed = fromString;
    for (std::size_t index = 0; index < parsed->size(); ++index) {
      std::optional<Json> memberSchema;
      if (node.tuple && index < node.tuple->size()) {
        memberSchema = (*node.tuple)[index];
      } else {
        memberSchema = node.rest;
      }
      if (!memberSchema) continue;
      const Json &item = (*parsed)[index];
      Result next = repairValue(item, *memberSchema, root, depth + 1);
      if (next.changed) {
        result[index] = std::move(next.value);
        changed = true;
      }
    }
    if (!changed) return Result{value, false};
    return Result{std::move(result), true};
  }

  if (!node.wrap) return Result{value, false};
  Result repaired = repairValue(value, *node.wrap, root, depth + 1);
  const Json *wrapType = member(*node.wrap, "type");
  bool compatible = false;
  if (wrapType && wrapType->is_string()) {
    const std::string typeName = wrapType->get<std::string>();
    if (typeName == "object") {
      compatible = util::isRecord(repaired.value);
    } else if (typeName == "array") {
      compatible = repaired.value.is_array();
    } else if (typeName == "integer") {
      compatible = repaired.value.is_number() && jsonIsSafeInteger(repaired.value);
    } else if (typeName == "number") {
      compatible = repaired.value.is_number() && jsonIsFiniteNumber(repaired.value);
    } else if (typeName == "string") {
      compatible = repaired.value.is_string();
    } else if (typeName == "boolean") {
      compatible = repaired.value.is_boolean();
    }
  }
  if (!compatible) return Result{value, false};
  Json wrapped = Json::array();
  wrapped.push_back(std::move(repaired.value));
  return Result{std::move(wrapped), true};
}

Result repairValue(const Json &value, const Json &schema, const Json &root, int depth) {
  if (depth > maxDepth) return Result{value, false};
  const Node node = compile(schema);

  switch (node.kind) {
    case Kind::None:
      return Result{value, false};
    case Kind::Ref: {
      const Json *definitions = member(root, node.defs.c_str());
      const Json *target = definitions ? member(*definitions, node.refName.c_str()) : nullptr;
      if (!target || !target->is_object()) return Result{value, false};
      return repairValue(value, *target, root, depth + 1);
    }
    case Kind::Types: {
      if ((value.is_null() && typeListContains(node.types, "null")) ||
          typeListContains(node.types, jsTypeof(value))) {
        return Result{value, false};
      }
      return repairValue(value, node.narrowed, root, depth + 1);
    }
    case Kind::Union: {
      if (value.is_null() || typeListContains(node.types, jsTypeof(value))) return Result{value, false};
      return repairValue(value, node.candidate, root, depth + 1);
    }
    case Kind::Number: {
      if (!value.is_string()) return Result{value, false};
      const std::string trimmed = trimJs(value.get<std::string>());
      if (trimmed.empty()) return Result{value, false};
      const double parsed = jsNumber(trimmed);
      if (!std::isfinite(parsed)) return Result{value, false};
      if (node.integer && !isSafeInteger(parsed)) return Result{value, false};
      return Result{jsonNumber(parsed), true};
    }
    case Kind::Boolean: {
      if (value.is_string()) {
        const std::string text = value.get<std::string>();
        if (text == "true") return Result{Json(true), true};
        if (text == "false") return Result{Json(false), true};
      }
      return Result{value, false};
    }
    case Kind::Object:
      return repairObject(value, node, root, depth);
    case Kind::Array:
      return repairArray(value, node, root, depth);
  }
  return Result{value, false};
}

bool isIdentifierSegment(const std::string &segment) {
  if (segment.empty()) return false;
  const auto first = static_cast<unsigned char>(segment[0]);
  if (!(std::isalpha(first) || first == '_' || first == '$')) return false;
  for (std::size_t index = 1; index < segment.size(); ++index) {
    const auto character = static_cast<unsigned char>(segment[index]);
    if (!(std::isalnum(character) || character == '_' || character == '$')) return false;
  }
  return true;
}

std::vector<std::string> splitOnDot(const std::string &text) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (true) {
    const std::size_t dot = text.find('.', start);
    if (dot == std::string::npos) {
      out.push_back(text.substr(start));
      break;
    }
    out.push_back(text.substr(start, dot - start));
    start = dot + 1;
  }
  return out;
}

}  // namespace

Result repair(const Json &value, const Json &schema, const Json &root, int depth) {
  return repairValue(value, schema, root, depth);
}

Result repair(const Json &value, const Json &schema) { return repairValue(value, schema, schema, 0); }

Result renameCwd(const Json &input) {
  if (!input.is_object() || !input.contains("cwd") || input.contains("workdir")) return Result{input, false};
  Json out = Json::object();
  for (auto entry = input.begin(); entry != input.end(); ++entry) {
    if (entry.key() == "cwd") continue;
    out[entry.key()] = entry.value();
  }
  out["workdir"] = input["cwd"];
  return Result{std::move(out), true};
}

std::string normalizedName(const std::string &name) {
  std::string out = name;
  for (char &character : out) {
    const auto byte = static_cast<unsigned char>(character);
    const bool allowed = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
                         (byte >= '0' && byte <= '9') || byte == '_' || byte == '-';
    if (!allowed) character = '_';
  }
  return out;
}

std::string qualifiedName(const Tool &tool) {
  const std::string normalized = normalizedName(tool.name);
  if (!tool.nameSpace) return normalized;
  return *tool.nameSpace + "." + normalized;
}

std::string toolExpression(const std::string &path) {
  std::string out = "tools";
  for (const std::string &segment : splitOnDot(path)) {
    if (isIdentifierSegment(segment)) {
      out += "." + segment;
    } else {
      out += "[" + Json(segment).dump() + "]";
    }
  }
  return out;
}

BeforeResult before(const BeforeEvent &event, const std::vector<Tool> &tools) {
  BeforeResult out;
  out.event = event;
  if (event.tool == "execute") return out;

  std::vector<Tool> effective;
  if (!event.info) effective = tools;

  std::optional<Tool> aliased;
  if (event.tool == "bash" || event.tool == "Bash") {
    for (const Tool &tool : effective) {
      if (tool.id == "shell") {
        aliased = tool;
        break;
      }
    }
  }

  std::optional<Tool> target;
  if (aliased) {
    target = aliased;
  } else {
    for (const Tool &tool : effective) {
      if (tool.id == event.tool || qualifiedName(tool) == event.tool) {
        target = tool;
        break;
      }
    }
  }

  std::optional<Tool> tool;
  if (event.info) tool = event.info;
  else if (target) tool = target;
  if (!tool) return out;

  const std::string called = event.tool;
  if (aliased) out.event.tool = aliased->id;

  if (out.event.tool == "shell") {
    Result renamed = renameCwd(out.event.input);
    out.event.input = std::move(renamed.value);
  }

  const Json &schema = tool->inputSchema;
  if (stringMemberEquals(schema, "type", "object")) {
    Result repaired = repair(out.event.input, schema, schema, 0);
    out.event.input = std::move(repaired.value);
  }

  if (!target || !util::isRecord(out.event.input)) return out;
  out.note = Note{called, target->id, toolExpression(qualifiedName(*target)), aliased.has_value()};
  return out;
}

std::optional<std::string> afterNote(const Note &call, bool codemode) {
  if (!codemode && !call.aliased) return std::nullopt;
  std::string body;
  if (!codemode) {
    body = "There is no \"" + call.called + "\" tool, so this ran as \"" + call.tool + "\". Call \"" + call.tool +
           "\" next time.";
  } else if (call.aliased) {
    body = "There is no \"" + call.called + "\" tool, so this ran inside execute as " + call.expression +
           "(input). Call it there next time.";
  } else {
    body = call.called + " is a Code Mode tool, so this ran inside execute as " + call.expression +
           "(input). Call it there next time.";
  }
  return "<tool-repair>\n" + body + "\n</tool-repair>";
}

Json withNoteContent(const std::string &note, const Json *content, const Json *output) {
  Json out = Json::array();
  out.push_back(Json{{"type", "text"}, {"text", note}});
  if (content) {
    if (content->is_string()) {
      out.push_back(Json{{"type", "text"}, {"text", content->get<std::string>()}});
      return out;
    }
    if (content->is_array() && !content->empty()) {
      for (const Json &item : *content) out.push_back(item);
      return out;
    }
  }
  std::string text;
  if (!output) {
    text = "undefined";
  } else if (output->is_string()) {
    text = output->get<std::string>();
  } else {
    text = util::canonicalJson(*output);
  }
  out.push_back(Json{{"type", "text"}, {"text", text}});
  return out;
}

std::string failureMessage(const std::string &note, const std::string &resolvedMessage) {
  return note + "\n\n" + resolvedMessage;
}

}  // namespace lazycode::schema::tool_input_repair
