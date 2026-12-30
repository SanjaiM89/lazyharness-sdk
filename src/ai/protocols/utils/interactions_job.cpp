#include "ai/protocols/utils/interactions_job.hpp"

#include <cctype>
#include <set>
#include <string_view>
#include <utility>

#include "ai/protocols/utils/gemini_generate_content.hpp"
#include "util/js_text.hpp"

namespace lazycode::ai::protocols::utils::interactions_job {
namespace {

bool isJsWhitespace(char16_t code) {
  switch (code) {
    case 0x0009:
    case 0x000a:
    case 0x000b:
    case 0x000c:
    case 0x000d:
    case 0x0020:
    case 0x00a0:
    case 0x1680:
    case 0x2028:
    case 0x2029:
    case 0x202f:
    case 0x205f:
    case 0x3000:
    case 0xfeff:
      return true;
    default:
      return code >= 0x2000 && code <= 0x200a;
  }
}

std::string trimJs(std::string_view value) {
  const std::u16string text = lazycode::util::utf8ToUtf16(value);
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && isJsWhitespace(text[begin])) begin++;
  while (end > begin && isJsWhitespace(text[end - 1])) end--;
  return lazycode::util::utf16ToUtf8(std::u16string_view(text).substr(begin, end - begin));
}

std::string asciiUpper(std::string value) {
  for (char &c : value) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return value;
}

Json modalityTokensToJson(const ModalityTokens &items) {
  Json out = Json::array();
  for (const auto &item : items) {
    Json entry = Json::object();
    entry["modality"] = item.modality;
    if (item.tokens) entry["tokens"] = *item.tokens;
    out.push_back(std::move(entry));
  }
  return out;
}

std::vector<shared::ModalityTokens> convertModality(const std::optional<ModalityTokens> &items) {
  std::vector<shared::ModalityTokens> out;
  if (!items) return out;
  out.reserve(items->size());
  for (const auto &item : *items) out.push_back(shared::ModalityTokens{item.modality, item.tokens});
  return out;
}

std::string encodeUriComponent(const std::string &value) {
  constexpr char hex[] = "0123456789ABCDEF";
  const auto isLetter = [](unsigned char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
  std::string out;
  for (const char raw : value) {
    const auto c = static_cast<unsigned char>(raw);
    const bool unreserved = isLetter(c) || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '!' ||
                            c == '~' || c == '*' || c == '\'' || c == '(' || c == ')';
    if (unreserved) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(hex[c >> 4]);
      out.push_back(hex[c & 0xf]);
    }
  }
  return out;
}

}  // namespace

std::optional<ModalityTokens> decodeModalityTokens(const Json &value) {
  if (!value.is_array()) return std::nullopt;
  try {
    ModalityTokens out;
    out.reserve(value.size());
    for (const auto &item : value) {
      lazycode::schema::ObjectDecoder fields(item);
      ModalityToken entry;
      entry.modality = fields.required<std::string>("modality");
      if (item.contains("tokens")) entry.tokens = fields.nullable<double>("tokens");
      out.push_back(std::move(entry));
    }
    return out;
  } catch (const lazycode::schema::DecodeFailure &) {
    return std::nullopt;
  }
}

const std::map<std::string, std::string> &statusTable() {
  static const std::map<std::string, std::string> table = {
      {"queued", "running"},        {"in_progress", "running"}, {"requires_continuation", "running"},
      {"requires_action", "completed"}, {"completed", "completed"}, {"incomplete", "completed"},
      {"idle", "completed"},        {"budget_exceeded", "completed"}, {"failed", "failed"},
      {"cancelled", "cancelled"},
  };
  return table;
}

std::optional<std::string> status(const std::string &native) {
  const auto &table = statusTable();
  const auto found = table.find(native);
  if (found == table.end()) return std::nullopt;
  return found->second;
}

const std::map<std::string, std::string> &failureTable() {
  static const std::map<std::string, std::string> table = {
      {"INVALID_ARGUMENT", "InvalidRequest"},       {"FAILED_PRECONDITION", "InvalidRequest"},
      {"OUT_OF_RANGE", "InvalidRequest"},           {"PERMISSION_DENIED", "Authentication"},
      {"UNAUTHENTICATED", "Authentication"},        {"RESOURCE_EXHAUSTED", "RateLimit"},
  };
  return table;
}

std::string failure(const std::optional<std::string> &code) {
  if (!code) return "Provider";
  const auto &table = failureTable();
  const auto found = table.find(*code);
  if (found == table.end()) return "Provider";
  return found->second;
}

std::optional<std::string> errorCode(const std::optional<std::string> &code) {
  if (!code) return std::nullopt;
  const std::size_t slash = code->rfind('/');
  std::string segment = slash == std::string::npos ? *code : code->substr(slash + 1);
  segment = asciiUpper(trimJs(segment));
  for (char &c : segment) {
    if (c == '-') c = '_';
  }
  if (segment.empty()) return std::nullopt;
  return segment;
}

bool blocked(const std::vector<std::string> &codes) {
  for (const auto &code : codes) {
    if (code == "CONTENT_BLOCKED" || gemini_generate_content::contentFiltered(code)) return true;
  }
  return false;
}

Reported reported(const Interaction &interaction) {
  Reported out;
  if (!interaction.errors) return out;
  for (const auto &error : *interaction.errors) {
    if (const auto code = errorCode(error.code)) out.codes.push_back(*code);
    if (error.message) {
      const std::string message = trimJs(*error.message);
      if (!message.empty()) out.messages.push_back(message);
    }
  }
  return out;
}

schema::Usage toUsage(const NativeUsage &usage, const std::string &key) {
  const auto input = usage.total_input_tokens;
  const auto thoughts = usage.total_thought_tokens;
  const auto output = shared::sumTokens({usage.total_output_tokens, thoughts});
  schema::Usage out;
  out.inputTokens = input;
  out.nonCachedInputTokens = shared::subtractTokens(input, usage.total_cached_tokens);
  out.cacheReadInputTokens = usage.total_cached_tokens;
  out.outputTokens = output;
  out.reasoningTokens = thoughts;
  out.totalTokens = shared::totalTokens(input, output, usage.total_tokens);
  gemini_generate_content::applyModalityUsage(
      out, shared::modalityUsage(convertModality(usage.input_tokens_by_modality),
                                 convertModality(usage.output_tokens_by_modality)));
  out.native = Json{{key, lazycode::schema::encodeValue(usage)}};
  return out;
}

std::vector<Content> modelOutputs(const Interaction &interaction) {
  std::vector<Content> out;
  if (!interaction.steps) return out;
  for (const auto &step : *interaction.steps) {
    if (step.type != "model_output" || !step.content) continue;
    out.insert(out.end(), step.content->begin(), step.content->end());
  }
  return out;
}

std::string itemPath(const std::string &path, const std::string &token) {
  return path + "/" + encodeUriComponent(token);
}

std::string cancelPath(const std::string &path, const std::string &token) {
  return itemPath(path, token) + "/cancel";
}

}  // namespace lazycode::ai::protocols::utils::interactions_job

namespace lazycode::schema {

using namespace lazycode::ai::protocols::utils::interactions_job;

Content Codec<Content>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Content out;
  out.type = fields.required<std::string>("type");
  if (value.contains("data")) out.data = fields.nullable<std::string>("data");
  if (value.contains("uri")) out.uri = fields.nullable<std::string>("uri");
  if (value.contains("mime_type")) out.mime_type = fields.nullable<std::string>("mime_type");
  if (value.contains("text")) out.text = fields.nullable<std::string>("text");
  return out;
}

Json Codec<Content>::encode(const Content &value) {
  Json out = Json::object();
  out["type"] = value.type;
  put(out, "data", value.data);
  put(out, "uri", value.uri);
  put(out, "mime_type", value.mime_type);
  put(out, "text", value.text);
  return out;
}

ModalityTokens Codec<ModalityTokens>::decode(const Json &value) {
  if (!value.is_array()) detail::mismatch("array", value);
  ModalityTokens out;
  out.reserve(value.size());
  for (const auto &item : value) {
    ObjectDecoder fields(item);
    ModalityToken entry;
    entry.modality = fields.required<std::string>("modality");
    if (item.contains("tokens")) entry.tokens = fields.nullable<double>("tokens");
    out.push_back(std::move(entry));
  }
  return out;
}

Json Codec<ModalityTokens>::encode(const ModalityTokens &value) { return modalityTokensToJson(value); }

NativeUsage Codec<NativeUsage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  NativeUsage out;
  if (value.contains("total_input_tokens")) out.total_input_tokens = fields.nullable<double>("total_input_tokens");
  if (value.contains("total_output_tokens")) out.total_output_tokens = fields.nullable<double>("total_output_tokens");
  if (value.contains("total_thought_tokens"))
    out.total_thought_tokens = fields.nullable<double>("total_thought_tokens");
  if (value.contains("total_cached_tokens")) out.total_cached_tokens = fields.nullable<double>("total_cached_tokens");
  if (value.contains("total_tokens")) out.total_tokens = fields.nullable<double>("total_tokens");
  if (value.contains("input_tokens_by_modality"))
    out.input_tokens_by_modality = decodeModalityTokens(value["input_tokens_by_modality"]);
  if (value.contains("output_tokens_by_modality"))
    out.output_tokens_by_modality = decodeModalityTokens(value["output_tokens_by_modality"]);
  static const std::set<std::string> known = {
      "total_input_tokens",   "total_output_tokens",      "total_thought_tokens",
      "total_cached_tokens",  "total_tokens",             "input_tokens_by_modality",
      "output_tokens_by_modality",
  };
  for (const auto &[key, field] : value.items()) {
    if (!known.contains(key)) out.rest[key] = field;
  }
  return out;
}

Json Codec<NativeUsage>::encode(const NativeUsage &value) {
  Json out = value.rest.is_object() ? value.rest : Json::object();
  put(out, "total_input_tokens", value.total_input_tokens);
  put(out, "total_output_tokens", value.total_output_tokens);
  put(out, "total_thought_tokens", value.total_thought_tokens);
  put(out, "total_cached_tokens", value.total_cached_tokens);
  put(out, "total_tokens", value.total_tokens);
  if (value.input_tokens_by_modality) out["input_tokens_by_modality"] = modalityTokensToJson(*value.input_tokens_by_modality);
  if (value.output_tokens_by_modality) out["output_tokens_by_modality"] = modalityTokensToJson(*value.output_tokens_by_modality);
  return out;
}

Step Codec<Step>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Step out;
  out.type = fields.required<std::string>("type");
  if (value.contains("content")) {
    const Json &content = value["content"];
    if (!content.is_null()) out.content = fields.required<std::vector<Content>>("content");
  }
  return out;
}

Json Codec<Step>::encode(const Step &value) {
  Json out = Json::object();
  out["type"] = value.type;
  if (value.content) out["content"] = encodeValue(*value.content);
  return out;
}

InteractionError Codec<InteractionError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  InteractionError out;
  if (value.contains("code")) out.code = fields.nullable<std::string>("code");
  if (value.contains("message")) out.message = fields.nullable<std::string>("message");
  return out;
}

Json Codec<InteractionError>::encode(const InteractionError &value) {
  Json out = Json::object();
  put(out, "code", value.code);
  put(out, "message", value.message);
  return out;
}

Interaction Codec<Interaction>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Interaction out;
  out.id = fields.required<std::string>("id");
  out.status = fields.required<std::string>("status");
  if (value.contains("model")) out.model = fields.nullable<std::string>("model");
  if (value.contains("steps")) {
    const Json &steps = value["steps"];
    if (!steps.is_null()) out.steps = fields.required<std::vector<Step>>("steps");
  }
  if (value.contains("usage")) {
    const Json &usage = value["usage"];
    if (!usage.is_null()) out.usage = fields.required<NativeUsage>("usage");
  }
  if (value.contains("errors")) {
    const Json &errors = value["errors"];
    if (!errors.is_null()) out.errors = fields.required<std::vector<InteractionError>>("errors");
  }
  return out;
}

Json Codec<Interaction>::encode(const Interaction &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["status"] = value.status;
  put(out, "model", value.model);
  if (value.steps) out["steps"] = encodeValue(*value.steps);
  if (value.usage) out["usage"] = encodeValue(*value.usage);
  if (value.errors) out["errors"] = encodeValue(*value.errors);
  return out;
}

}  // namespace lazycode::schema
