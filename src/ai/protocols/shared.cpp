#include "ai/protocols/shared.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <type_traits>

#include "ai/tool_updates.hpp"
#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::protocols::shared {

namespace {

std::string lowercase(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

std::string escapeSystemUpdateText(std::string text) {
  const auto replaceAll = [](std::string &target, const std::string &from, const std::string &to) {
    size_t position = 0;
    while ((position = target.find(from, position)) != std::string::npos) {
      target.replace(position, from.size(), to);
      position += to.size();
    }
  };
  replaceAll(text, "&", "&amp;");
  replaceAll(text, "<", "&lt;");
  replaceAll(text, ">", "&gt;");
  return text;
}

std::string contentType(const schema::ContentPart &part) {
  return std::visit(
      [](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, schema::TextPart>) return "text";
        else if constexpr (std::is_same_v<T, schema::MediaPart>) return "media";
        else if constexpr (std::is_same_v<T, schema::ToolCallPart>) return "tool-call";
        else if constexpr (std::is_same_v<T, schema::ToolResultPart>) return "tool-result";
        else if constexpr (std::is_same_v<T, schema::ReasoningPart>) return "reasoning";
        else if constexpr (std::is_same_v<T, schema::CompactionPart>) return "compaction";
        else return "effort";
      },
      part);
}

std::optional<double> finiteNonNegative(const Json &value) {
  if (!value.is_number()) return std::nullopt;
  const double number = value.get<double>();
  if (!std::isfinite(number) || number < 0) return std::nullopt;
  return number;
}

}  // namespace

std::optional<double> totalTokens(std::optional<double> inputTokens, std::optional<double> outputTokens,
                                  std::optional<double> total) {
  if (total) return total;
  if (!inputTokens && !outputTokens) return std::nullopt;
  return inputTokens.value_or(0) + outputTokens.value_or(0);
}

std::optional<double> subtractTokens(std::optional<double> total, std::optional<double> subtrahend) {
  if (!total) return std::nullopt;
  if (!subtrahend) return total;
  return std::max(0.0, *total - *subtrahend);
}

std::optional<double> sumTokens(const std::vector<std::optional<double>> &values) {
  const bool any = std::any_of(values.begin(), values.end(), [](const auto &value) { return value.has_value(); });
  if (!any) return std::nullopt;
  double sum = 0;
  for (const auto &value : values) sum += value.value_or(0);
  return sum;
}

double fitThinkingBudget(double budget, std::optional<double> maxTokens, double minimum) {
  if (!maxTokens || budget <= *maxTokens / 2) return budget;
  return std::max(minimum, std::floor(*maxTokens / 2));
}

std::optional<TokenFlow> tokenFlow(std::optional<double> input, std::optional<double> output) {
  const auto meter = [](std::optional<double> tokens) -> std::optional<TokenMeter> {
    if (!tokens || *tokens <= 0) return std::nullopt;
    return TokenMeter{tokens};
  };
  const auto inputMeter = meter(input);
  const auto outputMeter = meter(output);
  if (!inputMeter && !outputMeter) return std::nullopt;
  return TokenFlow{inputMeter, outputMeter};
}

ModalityUsage modalityUsage(const std::vector<ModalityTokens> &input, const std::vector<ModalityTokens> &output) {
  const auto count = [](const std::vector<ModalityTokens> &counts, const std::string &modality) {
    double sum = 0;
    for (const auto &item : counts) {
      if (lowercase(item.modality) == modality) sum += item.tokens.value_or(0);
    }
    return sum;
  };
  const auto flow = [&](const std::string &modality) {
    return tokenFlow(count(input, modality), count(output, modality));
  };
  return ModalityUsage{flow("image"), flow("audio"), flow("video")};
}

std::string joinText(const std::vector<std::string> &texts) {
  std::string out;
  for (size_t index = 0; index < texts.size(); ++index) {
    if (index > 0) out += '\n';
    out += texts[index];
  }
  return out;
}

std::string wrapSystemUpdate(const std::vector<std::string> &texts) {
  return "<system-update>\n" + escapeSystemUpdateText(joinText(texts)) + "\n</system-update>";
}

namespace {

template <class T>
struct IsVariant : std::false_type {};
template <class... Ts>
struct IsVariant<std::variant<Ts...>> : std::true_type {};

// Collects a text part; whether the part is text at all.
bool appendTextPart(const schema::TextPart &part, std::vector<schema::TextPart> &content) {
  content.push_back(part);
  return true;
}

template <class Part>
bool appendTextPart(const Part &part, std::vector<schema::TextPart> &content) {
  if constexpr (IsVariant<Part>::value) {
    return std::visit(
        [&](const auto &item) {
          using Item = std::decay_t<decltype(item)>;
          if constexpr (std::is_same_v<Item, schema::TextPart>)
            return appendTextPart(item, content);
          else
            return false;
        },
        part);
  } else {
    (void)part;
    (void)content;
    return false;
  }
}

}  // namespace

lazycode::Result<schema::TextPart, schema::AIError> wrappedSystemUpdate(const std::string &route,
                                                                      const schema::Message &message) {
  using Outcome = lazycode::Result<schema::TextPart, schema::AIError>;
  std::vector<schema::TextPart> content;
  bool supported = true;
  std::visit(
      [&](const auto &msg) {
        for (const auto &part : msg.content)
          supported = appendTextPart(part, content) && supported;
      },
      message);
  if (!supported) return Outcome::err(unsupportedContent(route, "system", {"text"}));
  std::vector<std::string> texts;
  for (const auto &part : content) texts.push_back(part.text);
  schema::TextPart out{.text = wrapSystemUpdate(texts)};
  if (!content.empty()) out.cache = content.back().cache;
  return Outcome::ok(std::move(out));
}

namespace {

// Array.from counts code points, so clamp on UTF-8 sequence leaders.
std::string clampPromptCacheKey(const std::string &value) {
  size_t count = 0;
  size_t index = 0;
  while (index < value.size() && count < OPENAI_PROMPT_CACHE_KEY_MAX_LENGTH) {
    const auto lead = static_cast<unsigned char>(value[index]);
    size_t width = 1;
    if ((lead & 0xE0) == 0xC0) width = 2;
    else if ((lead & 0xF0) == 0xE0) width = 3;
    else if ((lead & 0xF8) == 0xF0) width = 4;
    index = std::min(value.size(), index + width);
    count += 1;
  }
  return value.substr(0, index);
}

}  // namespace

std::optional<bool> acceptsAffinity(const model::Model &value) {
  if (!value.language || !value.language->capabilities || !value.language->capabilities->cache)
    return std::nullopt;
  const auto &cache = *value.language->capabilities->cache;
  if (std::holds_alternative<bool>(cache)) return std::nullopt;
  return std::get<schema::Capabilities::Cache>(cache).affinity;
}

bool sendsPromptCacheKey(const route::Request &request) {
  if (request.cache && std::holds_alternative<std::string>(*request.cache) &&
      std::get<std::string>(*request.cache) == "none")
    return false;
  return acceptsAffinity(request.model) != std::optional<bool>(false);
}

std::optional<std::string> promptCacheKey(const route::Request &request) {
  if (!sendsPromptCacheKey(request) || !request.affinity) return std::nullopt;
  return clampPromptCacheKey(*request.affinity);
}

std::optional<std::string> mediaUrl(const media::Asset &asset) {
  if (const auto *urlSource = std::get_if<media::UrlSource>(&asset.source)) return urlSource->url;
  return std::nullopt;
}

lazycode::Result<MediaReference, schema::AIError> mediaReference(const media::Asset &asset,
                                                                 const std::optional<schema::ProviderID> &provider,
                                                                 const std::string &label) {
  using Outcome = lazycode::Result<MediaReference, schema::AIError>;
  if (const auto inlineValue = asset.inline_()) return Outcome::ok(MediaReference{"dataUrl", inlineValue->dataUrl});
  if (const auto remote = mediaUrl(asset)) return Outcome::ok(MediaReference{"url", *remote});
  if (const auto *refSource = std::get_if<media::RefSource>(&asset.source)) {
    if (provider && refSource->provider == *provider) return Outcome::ok(MediaReference{"ref", refSource->id});
  }
  std::string accepted;
  if (provider) accepted = ", and " + *provider + " references";
  std::string got;
  if (const auto *refSource = std::get_if<media::RefSource>(&asset.source)) {
    got = "; got " + refSource->provider + ":" + refSource->id;
  }
  return Outcome::err(invalidRequest(label + " accepts inline bytes, data URLs, http(s) URLs" + accepted + got));
}

schema::AIError inlineRequired(const std::string &route, const media::Asset &asset) {
  return invalidRequest(route + " requires inline media (bytes or base64); " + std::string(media::tag(asset.source)) +
                        " sources must be materialized first");
}

lazycode::Result<media::Inline, schema::AIError> requireInlineMedia(const std::string &route,
                                                                    const media::Asset &asset) {
  using Outcome = lazycode::Result<media::Inline, schema::AIError>;
  const auto inlineValue = asset.inline_();
  if (inlineValue) return Outcome::ok(*inlineValue);
  return Outcome::err(inlineRequired(route, asset));
}

schema::MediaPart toolFileMedia(const lazycode::schema::tool::FileContent &item) {
  return schema::MediaPart{media::fromToolFile(item.uri, item.mime), item.name, std::nullopt, std::nullopt};
}

std::string toolResultText(const schema::ToolResultPart &part) {
  return std::visit(
      [](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, schema::ToolResultContent>) {
          Json out = Json::array();
          for (const auto &entry : item.value) out.push_back(lazycode::schema::encode<lazycode::schema::tool::Content>(entry));
          return out.dump();
        } else if constexpr (std::is_same_v<T, schema::ToolResultText> ||
                             std::is_same_v<T, schema::ToolResultError>) {
          if (item.value.is_string()) return item.value.template get<std::string>();
          return item.value.dump();
        } else {
          return item.value.dump();
        }
      },
      part.result);
}

std::string errorText(const std::exception_ptr &error) {
  if (!error) return "undefined";
  try {
    std::rethrow_exception(error);
  } catch (const std::exception &exception) {
    return exception.what();
  } catch (...) {
    return "Unknown stream error";
  }
}

std::string errorText(const Json &error) {
  if (error.is_string()) return error.get<std::string>();
  if (error.is_number() || error.is_boolean()) return error.dump();
  if (error.is_null()) return "null";
  if (error.is_object() && error.contains("message") && error["message"].is_string()) {
    return error["message"].get<std::string>();
  }
  return "Unknown stream error";
}

schema::AIError invalidRequest(const std::string &message, std::optional<schema::Defect> cause) {
  schema::InvalidRequest reason;
  reason.message = message;
  reason.cause = std::move(cause);
  return schema::AIError{reason, std::nullopt};
}

schema::AIError unsupportedOperation(const std::string &operation, const std::string &message,
                                     std::optional<schema::ProviderID> provider,
                                     std::optional<std::string> route) {
  schema::Unsupported reason;
  reason.message = message;
  reason.operation = operation;
  reason.provider = std::move(provider);
  reason.route = std::move(route);
  return schema::AIError{reason, std::nullopt};
}

schema::AIError eventError(const std::string &route, const std::string &message,
                           std::optional<std::string> body) {
  schema::InvalidOutput reason;
  reason.message = message;
  reason.route = route;
  reason.body = body;
  reason.code = lazycode::ai::utils::provider_codes::reportedCode(body, std::nullopt);
  return schema::AIError{reason, std::nullopt};
}

lazycode::Result<Json, schema::AIError> parseJson(const std::string &route, const std::string &input,
                                                  const std::string &message) {
  try {
    return lazycode::Result<Json, schema::AIError>::ok(lazycode::ai::utils::json::decodeJson(input));
  } catch (...) {
    return lazycode::Result<Json, schema::AIError>::err(eventError(route, message, input));
  }
}

lazycode::Result<Json, schema::AIError> parseToolInput(const std::string &route, const std::string &name,
                                                       const std::string &raw) {
  return parseJson(route, raw.empty() ? "{}" : raw, "Invalid JSON input for " + route + " tool call " + name);
}

bool supportsContent(const schema::ContentPart &part, const std::vector<std::string> &types) {
  const std::string type = contentType(part);
  return std::find(types.begin(), types.end(), type) != types.end();
}

std::string formatContentTypes(const std::vector<std::string> &types) {
  if (types.size() <= 1) return types.empty() ? "" : types[0];
  if (types.size() == 2) return types[0] + " and " + types[1];
  std::string out;
  for (size_t index = 0; index + 1 < types.size(); ++index) {
    if (index > 0) out += ", ";
    out += types[index];
  }
  return out + ", and " + types.back();
}

schema::AIError unsupportedContent(const std::string &route, const std::string &role,
                                   const std::vector<std::string> &types) {
  return invalidRequest(route + " " + role + " messages only support " + formatContentTypes(types) +
                        " content for now");
}

schema::Usage::Cost charged(double usd) { return schema::Usage::Cost{usd, schema::Usage::Cost::Source::provider}; }

std::optional<schema::Usage::Cost> reportedBilling(const Json &usage, const std::vector<Json> &frames) {
  if (usage.is_object() && usage.contains("cost")) {
    if (const auto cost = finiteNonNegative(usage["cost"])) return charged(*cost);
  }
  for (const auto &frame : frames) {
    if (!frame.is_object() || !frame.contains("copilot_usage") || !frame["copilot_usage"].is_object()) continue;
    const Json &copilot = frame["copilot_usage"];
    if (!copilot.contains("total_nano_aiu")) continue;
    if (const auto nanoAiu = finiteNonNegative(copilot["total_nano_aiu"])) {
      return charged(*nanoAiu / 100'000'000'000.0);
    }
  }
  return std::nullopt;
}

std::optional<schema::Usage> xaiUsage(const Json &usage) {
  if (!usage.is_object() || !usage.contains("cost_in_usd_ticks")) return std::nullopt;
  const auto ticks = finiteNonNegative(usage["cost_in_usd_ticks"]);
  if (!ticks) return std::nullopt;
  schema::Usage out;
  out.cost = charged(*ticks / 10'000'000'000.0);
  return out;
}

std::optional<std::string> contentFilterCategory(const std::vector<Json> &sources) {
  for (const auto &source : sources) {
    if (!source.is_object()) continue;
    for (const auto &[name, value] : source.items()) {
      if (value.is_object() && value.contains("filtered")) {
        if (value["filtered"].is_boolean() && value["filtered"].get<bool>()) return name;
        continue;
      }
      if (value.is_boolean()) {
        if (value.get<bool>()) return name;
        continue;
      }
      if (!value.is_null()) return name;
    }
  }
  return std::nullopt;
}

// --- request flattening -----------------------------------------------------

namespace {

std::vector<schema::ToolEntry> allTools(const std::vector<schema::ToolEntry> &tools,
                                        const std::vector<schema::Message> &messages) {
  std::vector<schema::ToolEntry> all = tools;
  for (const auto &message : messages) {
    if (const auto update = toolsUpdate(message)) all.insert(all.end(), update->add.begin(), update->add.end());
  }
  return all;
}

std::set<std::string> declaredToolNames(const std::vector<schema::ToolEntry> &tools) {
  std::set<std::string> declared;
  for (const auto &tool : flattenTools(tools)) declared.insert(tool.name);
  return declared;
}

std::vector<schema::ToolEntry> asEntries(std::vector<schema::ToolDefinition> definitions) {
  std::vector<schema::ToolEntry> entries;
  entries.reserve(definitions.size());
  for (auto &definition : definitions) entries.push_back(std::move(definition));
  return entries;
}

// Tool calls and results both carry a name and an optional namespace.
template <class Part>
Part flattenToolName(const Part &part, const std::set<std::string> &declared) {
  const std::string flat = part.nameSpace.has_value() ? *part.nameSpace + "_" + part.name : part.name;
  std::string name;
  if (declared.count(flat) != 0) {
    name = flat;
  } else {
    // Providers reject characters such as Code Mode's dots when a call is
    // replayed, so undeclared names become provider-safe.
    for (const char character : flat) {
      const bool safe = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
                        (character >= '0' && character <= '9') || character == '_' || character == '-';
      name.push_back(safe ? character : '_');
    }
    if (name.empty()) name = "_";
  }
  if (name == part.name && !part.nameSpace.has_value()) return part;
  Part out = part;
  out.name = name;
  out.nameSpace.reset();
  return out;
}

void namespacedPaths(const std::vector<schema::ToolEntry> &tools, const std::vector<std::string> &path,
                     std::map<std::string, std::string> &out) {
  for (const auto &tool : tools) {
    const auto *toolNamespace = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool);
    if (toolNamespace != nullptr && *toolNamespace) {
      std::vector<std::string> next = path;
      next.push_back((*toolNamespace)->name);
      namespacedPaths((*toolNamespace)->tools, next, out);
      continue;
    }
    if (path.empty()) continue;
    std::string dotted;
    std::string flat;
    for (const auto &item : path) {
      dotted += item + ".";
      flat += item + "_";
    }
    dotted += nameOf(tool);
    flat += nameOf(tool);
    out[dotted] = flat;
  }
}

// A forced choice names a namespaced tool by its path; point it at the flat name.
std::optional<schema::ToolChoice> flattenToolChoice(const std::optional<schema::ToolChoice> &choice,
                                                    const std::vector<schema::ToolEntry> &tools,
                                                    const std::set<std::string> &declared) {
  if (!choice.has_value() || choice->type != "tool" || !choice->name.has_value()) return choice;
  if (declared.count(*choice->name) != 0) return choice;
  std::map<std::string, std::string> paths;
  namespacedPaths(tools, {}, paths);
  const auto found = paths.find(*choice->name);
  if (found == paths.end()) return choice;
  schema::ToolChoice next = *choice;
  next.name = found->second;
  return next;
}

template <class Part>
bool flattenParts(std::vector<Part> &parts, const std::set<std::string> &declared) {
  bool changed = false;
  for (auto &part : parts) {
    std::visit(
        [&](auto &item) {
          using T = std::decay_t<decltype(item)>;
          if constexpr (std::is_same_v<T, schema::ToolCallPart> || std::is_same_v<T, schema::ToolResultPart>) {
            auto next = flattenToolName(item, declared);
            if (!(next == item)) {
              item = std::move(next);
              changed = true;
            }
          }
        },
        part);
  }
  return changed;
}

bool flattenParts(std::vector<schema::ToolResultPart> &parts, const std::set<std::string> &declared) {
  bool changed = false;
  for (auto &part : parts) {
    auto next = flattenToolName(part, declared);
    if (!(next == part)) {
      part = std::move(next);
      changed = true;
    }
  }
  return changed;
}

}  // namespace

FlattenedRequest flattenRequestFields(const std::vector<schema::ToolEntry> &tools,
                                      const std::vector<schema::Message> &messages,
                                      const std::optional<schema::ToolChoice> &toolChoice) {
  const auto all = allTools(tools, messages);
  const auto declared = declaredToolNames(all);

  FlattenedRequest out;
  out.tools = asEntries(flattenTools(tools));
  out.toolChoice = flattenToolChoice(toolChoice, all, declared);

  std::vector<schema::ToolEntry> folded = tools;
  for (const auto &message : messages) {
    if (const auto *system = std::get_if<schema::SystemMessage>(&message); system != nullptr && system->tools) {
      const auto next = foldTools(folded, system->tools->add, system->tools->remove);
      // A redefined namespace drops tools only the namespace shows, so name
      // them as explicit removals.
      const auto remove = withdrawnTools(folded, next);
      folded = next;
      schema::SystemMessage flattened = *system;
      flattened.tools = schema::ToolChanges{asEntries(flattenTools(system->tools->add)), remove};
      out.messages.push_back(std::move(flattened));
      continue;
    }
    if (const auto *assistant = std::get_if<schema::AssistantMessage>(&message)) {
      schema::AssistantMessage flattened = *assistant;
      if (flattenParts(flattened.content, declared)) {
        out.messages.push_back(std::move(flattened));
      } else {
        out.messages.push_back(message);
      }
      continue;
    }
    if (const auto *tool = std::get_if<schema::ToolMessage>(&message)) {
      schema::ToolMessage flattened = *tool;
      if (flattenParts(flattened.content, declared)) {
        out.messages.push_back(std::move(flattened));
      } else {
        out.messages.push_back(message);
      }
      continue;
    }
    out.messages.push_back(message);
  }
  return out;
}

}  // namespace lazycode::ai::protocols::shared
