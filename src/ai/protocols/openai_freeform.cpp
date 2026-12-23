#include "ai/protocols/openai_freeform.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "ai/protocols/shared.hpp"
#include "ai/tool_updates.hpp"
#include "ai/utils/json.hpp"
#include "ai/utils/record.hpp"

namespace lazycode::ai::protocols::openai_freeform {

namespace {

using lazycode::schema::tool::Freeform;

const Json *member(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

std::string larkString(const std::string &text) { return lazycode::ai::utils::json::encodeJson(text); }

const std::vector<std::string> &requiredNames(const Json &schema) {
  static const std::vector<std::string> empty;
  std::vector<std::string> names;
  if (const Json *required = member(schema, "required"); required != nullptr && required->is_array()) {
    for (const auto &item : *required)
      if (item.is_string()) names.push_back(item.get<std::string>());
    static thread_local std::vector<std::string> local;
    local = std::move(names);
    return local;
  }
  return empty;
}

double minimum(const Json &schema) {
  double lowest = -std::numeric_limits<double>::infinity();
  if (const Json *value = member(schema, "minimum"); value != nullptr && value->is_number())
    lowest = std::max(lowest, value->get<double>());
  if (const Json *value = member(schema, "exclusiveMinimum"); value != nullptr && value->is_number())
    lowest = std::max(lowest, value->get<double>() + 1);
  return lowest;
}

std::optional<std::string> valueRule(const Json &schema) {
  if (const Json *values = member(schema, "enum"); values != nullptr && values->is_array()) {
    if (values->empty()) return std::nullopt;
    std::string out = "(";
    for (size_t index = 0; index < values->size(); ++index) {
      if (index != 0) out += " | ";
      out += larkString(lazycode::ai::utils::json::encodeJson((*values)[index]));
    }
    return out + ")";
  }
  const Json *type = member(schema, "type");
  const std::string name = type != nullptr && type->is_string() ? type->get<std::string>() : "";
  if (name == "boolean") return std::string("(\"true\" | \"false\")");
  if (name == "number")
    return std::string("/-?(?:0|[1-9][0-9]*)(?:\\.[0-9]+)?(?:[eE][+-]?[0-9]+)?/");
  if (name == "string") return std::string("/\"(?:[^\"\\\\\\x00-\\x1f]|\\\\[\"\\\\\\/bfnrt]|\\\\u[0-9a-fA-F]{4})*\"/");
  if (name != "integer") return std::nullopt;
  const double lowest = minimum(schema);
  if (lowest >= 1) return std::string("/[1-9][0-9]*/");
  return lowest >= 0 ? std::optional<std::string>("/0|[1-9][0-9]*/")
                     : std::optional<std::string>("/-?(?:0|[1-9][0-9]*)/");
}

Json sample(const Json &schema) {
  if (const Json *values = member(schema, "enum"); values != nullptr && values->is_array() && !values->empty())
    return (*values)[0];
  const Json *type = member(schema, "type");
  const std::string name = type != nullptr && type->is_string() ? type->get<std::string>() : "";
  if (name == "boolean") return true;
  if (name == "string") return "...";
  return std::max(1.0, minimum(schema));
}

std::string escapeRegex(const std::string &character) {
  std::string out;
  for (const char value : character) {
    if (std::string("\\^$.*+?()[]{}|/").find(value) != std::string::npos) out += '\\';
    out += value;
  }
  return out;
}

std::string escapeClass(const std::string &character) {
  std::string out;
  for (const char value : character) {
    if (std::string("\\]^ -/").find(value) != std::string::npos && value != ' ') out += '\\';
    out += value;
  }
  return out;
}

// A regex for text that does not start with `prefix`: it differs from the
// prefix at some character, or is a shorter prefix of it.
std::string notStartingWith(const std::string &prefix) {
  std::vector<std::string> differs;
  std::vector<std::string> shorter;
  for (size_t index = 0; index < prefix.size(); ++index) {
    const std::string head = escapeRegex(prefix.substr(0, index));
    differs.push_back(head + "[^" + escapeClass(prefix.substr(index, 1)) + "]");
    if (index + 1 < prefix.size()) shorter.push_back(escapeRegex(prefix.substr(0, index + 1)));
  }
  std::string first = "(?:";
  for (size_t index = 0; index < differs.size(); ++index) {
    if (index != 0) first += "|";
    first += differs[index];
  }
  first += ")[\\s\\S]*";
  std::string out = first;
  for (const auto &value : shorter) out += "|" + value;
  return out;
}

std::string describe(const std::string &field, const std::vector<OptionField> &fields) {
  std::vector<OptionField> required;
  for (const auto &item : fields)
    if (item.required) required.push_back(item);
  std::vector<OptionField> example = required;
  if (example.empty()) {
    const auto boolean = std::find_if(fields.begin(), fields.end(), [](const OptionField &item) {
      const Json *type = member(item.schema, "type");
      return type != nullptr && *type == "boolean";
    });
    example.push_back(boolean != fields.end() ? *boolean : fields.front());
  }
  std::vector<std::string> lines;
  lines.push_back(required.empty()
                      ? "To set the parameters below, start with a `" + std::string(PREFIX) +
                            "` line holding a JSON object of them, then write `" + field +
                            "` from the next line. Leave the line out to use the defaults."
                      : "Start with a `" + std::string(PREFIX) +
                            "` line holding a JSON object of the parameters below, then write `" + field +
                            "` from the next line.");
  for (const auto &item : fields) {
    std::string line = "- `" + item.name + "` (";
    const Json *values = member(item.schema, "enum");
    if (values != nullptr && values->is_array()) {
      line += "one of ";
      for (size_t index = 0; index < values->size(); ++index) {
        if (index != 0) line += ", ";
        line += lazycode::ai::utils::json::encodeJson((*values)[index]);
      }
    } else {
      const Json *type = member(item.schema, "type");
      line += type != nullptr && type->is_string() ? type->get<std::string>() : "undefined";
    }
    line += item.required ? ", required)" : ")";
    if (const Json *description = member(item.schema, "description");
        description != nullptr && description->is_string())
      line += ": " + description->get<std::string>();
    lines.push_back(std::move(line));
  }
  lines.push_back("For example:");
  std::string exampleLine = std::string(PREFIX) + " {";
  for (size_t index = 0; index < example.size(); ++index) {
    if (index != 0) exampleLine += ", ";
    exampleLine += lazycode::ai::utils::json::encodeJson(example[index].name) + ": " +
                   lazycode::ai::utils::json::encodeJson(sample(example[index].schema));
  }
  lines.push_back(exampleLine + "}");
  lines.push_back("<" + field + ">");
  std::string out;
  for (size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out += "\n";
    out += lines[index];
  }
  return out;
}

std::string renameStart(const std::string &grammar) {
  size_t lineStart = 0;
  while (lineStart <= grammar.size()) {
    const size_t lineEnd = grammar.find('\n', lineStart);
    const std::string line =
        grammar.substr(lineStart, lineEnd == std::string::npos ? std::string::npos : lineEnd - lineStart);
    size_t index = 0;
    while (index < line.size() && (line[index] == ' ' || line[index] == '\t')) index += 1;
    if (line.compare(index, 5, "start") == 0) {
      size_t after = index + 5;
      while (after < line.size() && (line[after] == ' ' || line[after] == '\t')) after += 1;
      if (after < line.size() && line[after] == ':') {
        std::string out = grammar;
        out.replace(lineStart + index, 5, "fb_start");
        return out;
      }
    }
    if (lineEnd == std::string::npos) break;
    lineStart = lineEnd + 1;
  }
  return grammar;
}

std::string escapeSlashes(const std::string &pattern) {
  std::string out;
  for (size_t index = 0; index < pattern.size(); ++index) {
    if (pattern[index] == '\\' && index + 1 < pattern.size() && pattern[index + 1] == '/') {
      out += "\\/";
      index += 1;
    } else if (pattern[index] == '/') {
      out += "\\/";
    } else {
      out += pattern[index];
    }
  }
  return out;
}

std::string lineGrammar(const std::vector<OptionField> &fields, const std::vector<std::string> &rules,
                        const Freeform &format) {
  const bool isText = std::holds_alternative<lazycode::schema::tool::FreeformText>(format);
  const std::string body = isText ? "ff_body" : "fb_start";
  const std::string plain = isText ? "ff_plain" : body;
  const bool anyRequired = std::any_of(fields.begin(), fields.end(), [](const OptionField &item) {
    return item.required;
  });
  std::vector<std::string> lines;
  lines.push_back("start: ff_line " + body + (anyRequired ? "" : " | " + plain));
  const std::string space = "\" *\"";
  lines.push_back("ff_line: " + larkString(PREFIX) + " " + space + " \"{\" " + space + " ff_pair (" + space +
                  " \",\" " + space + " ff_pair)* " + space + " \"}\" \"\\n\"");
  std::string pairs;
  for (size_t index = 0; index < fields.size(); ++index) {
    if (index != 0) pairs += " | ";
    pairs += larkString(lazycode::ai::utils::json::encodeJson(fields[index].name)) + " " + space + " \":\" " +
             space + " " + rules[index];
  }
  lines.push_back("ff_pair: " + pairs);
  if (isText) {
    lines.push_back("ff_body: /[\\s\\S]+/");
    lines.push_back("ff_plain: /" + notStartingWith(PREFIX) + "/");
  } else if (std::holds_alternative<lazycode::schema::tool::FreeformRegex>(format)) {
    lines.push_back("fb_start: /" + escapeSlashes(std::get<lazycode::schema::tool::FreeformRegex>(format).pattern) + "/");
  } else {
    lines.push_back(renameStart(std::get<lazycode::schema::tool::FreeformLark>(format).grammar));
  }
  std::string out;
  for (size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out += "\n";
    out += lines[index];
  }
  return out;
}

Json pick(const std::vector<OptionField> &fields, const Json &input) {
  Json out = Json::object();
  for (const auto &item : fields) {
    const auto found = input.find(item.name);
    if (found != input.end()) out[item.name] = *found;
  }
  return out;
}

}  // namespace

std::optional<Custom> resolve(const schema::ToolDefinition &tool, const std::vector<std::string> &formats) {
  const auto field = schema::freeformField(tool.inputSchema, tool.freeform);
  if (!tool.freeform || tool.native || !field) return std::nullopt;
  const std::string format = std::string(lazycode::schema::tool::toString(lazycode::schema::tool::format(*tool.freeform)));
  if (std::find(formats.begin(), formats.end(), format) == formats.end()) return std::nullopt;
  const bool lark = std::find(formats.begin(), formats.end(), "lark") != formats.end();
  const auto &required = requiredNames(tool.inputSchema);
  std::vector<OptionField> fields;
  if (const Json *properties = member(tool.inputSchema, "properties");
      properties != nullptr && properties->is_object()) {
    for (const auto &[name, schema] : properties->items()) {
      if (name == *field) continue;
      fields.push_back(OptionField{
          .name = name,
          .schema = lazycode::ai::utils::record::isRecord(schema) ? schema : Json::object(),
          .required = std::find(required.begin(), required.end(), name) != required.end(),
      });
    }
  }
  if (fields.empty()) return Custom{.field = *field, .format = *tool.freeform, .options = std::nullopt};
  std::vector<std::string> rules;
  for (const auto &item : fields) {
    const auto rule = valueRule(item.schema);
    if (rule) rules.push_back(*rule);
  }
  if (rules.size() != fields.size() || (!lark && format != "text")) return std::nullopt;
  return Custom{.field = *field,
                .format = *tool.freeform,
                .options = CustomOptions{.fields = fields,
                                         .description = describe(*field, fields),
                                         .grammar = lark ? std::optional<std::string>(lineGrammar(
                                                               fields, rules, *tool.freeform))
                                                         : std::nullopt}};
}

std::map<std::string, Custom> tools(const route::Request &request) {
  std::vector<std::string> formats;
  if (request.model.language && request.model.language->capabilities &&
      request.model.language->capabilities->tools && request.model.language->capabilities->tools->freeform)
    formats = *request.model.language->capabilities->tools->freeform;
  std::vector<schema::ToolEntry> entries = request.tools;
  for (const auto &message : request.messages) {
    const auto update = toolsUpdate(message);
    if (!update) continue;
    entries.insert(entries.end(), update->add.begin(), update->add.end());
  }
  std::map<std::string, Custom> out;
  for (const auto &tool : lazycode::ai::flattenTools(entries)) {
    const auto custom = resolve(tool, formats);
    if (custom) out[tool.name] = *custom;
  }
  return out;
}

std::optional<Grammar> grammar(const Custom &custom) {
  if (custom.options)
    return custom.options->grammar ? std::optional<Grammar>(Grammar{"lark", *custom.options->grammar})
                                  : std::nullopt;
  const auto format = lazycode::schema::tool::format(custom.format);
  if (format == lazycode::schema::tool::FreeformFormat::text) return std::nullopt;
  if (format == lazycode::schema::tool::FreeformFormat::regex)
    return Grammar{"regex", std::get<lazycode::schema::tool::FreeformRegex>(custom.format).pattern};
  return Grammar{"lark", std::get<lazycode::schema::tool::FreeformLark>(custom.format).grammar};
}

std::string description(const schema::ToolDefinition &tool, const Custom &custom) {
  return custom.options ? tool.description + "\n\n" + custom.options->description : tool.description;
}

std::string toRaw(const Custom &custom, const Json &input, const std::optional<Json> &header) {
  const Json *value = input.is_object() ? member(input, custom.field.c_str()) : nullptr;
  if (value == nullptr || !value->is_string() || !input.is_object())
    return lazycode::ai::utils::json::encodeJson(input.is_null() ? Json::object() : input);
  const std::vector<OptionField> fields = custom.options ? custom.options->fields : std::vector<OptionField>{};
  const std::string options = lazycode::ai::utils::json::encodeJson(pick(fields, input));
  if (options == "{}") return value->get<std::string>();
  std::optional<Json> saved;
  if (header && header->is_string()) saved = detail::decodeLine(header->get<std::string>());
  const bool same = saved && lazycode::ai::utils::json::encodeJson(pick(fields, *saved)) == options;
  return (same ? header->get<std::string>() : std::string(PREFIX) + " " + options) + "\n" +
         value->get<std::string>();
}

Parsed parse(const std::optional<Custom> &custom, const std::string &raw) {
  const size_t end = raw.find('\n');
  const std::string prefix = PREFIX;
  if (!custom || !custom->options || raw.rfind(prefix, 0) != 0 || end == std::string::npos)
    return Parsed{.input = lazycode::ai::utils::json::encodeJson(Json{{detail::fieldOf(custom), raw}}), .header = std::nullopt};
  const std::string header = raw.substr(0, end);
  const auto options = detail::decodeLine(header);
  if (!options) return Parsed{.input = raw, .header = std::nullopt};
  Json merged = *options;
  merged[custom->field] = raw.substr(end + 1);
  return Parsed{.input = lazycode::ai::utils::json::encodeJson(merged), .header = header};
}

std::string streamStart(const std::optional<Custom> &custom, const std::string &raw) {
  return "{" + lazycode::ai::utils::json::encodeJson(detail::fieldOf(custom)) + ":\"" + streamDelta(raw);
}

std::string streamDelta(const std::string &raw) {
  const std::string encoded = lazycode::ai::utils::json::encodeJson(raw);
  return encoded.substr(1, encoded.size() - 2);
}

Json metadata(const std::string &itemId, bool custom) {
  Json out{{"itemId", itemId}};
  if (custom) out["custom"] = true;
  return out;
}

bool keepsItemID(const std::optional<Json> &native, const std::string &key, bool custom) {
  if (!native || !native->is_object()) return !custom;
  const auto found = native->find(key);
  if (found == native->end() || !found->is_object()) return !custom;
  const auto flag = found->find("custom");
  const bool arrivedCustom = flag != found->end() && flag->is_boolean() && flag->get<bool>();
  return arrivedCustom == custom;
}

}  // namespace lazycode::ai::protocols::openai_freeform
