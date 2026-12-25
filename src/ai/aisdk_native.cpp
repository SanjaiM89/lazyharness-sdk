#include "ai/aisdk_native.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace lazycode::ai::aisdk_native {
namespace {

using Json = lazycode::schema::Json;

Json mergeRecords(const Json &base, const Json &overlay);

const Json *field(const Json &object, std::string_view key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(std::string(key));
  if (found == object.end()) return nullptr;
  return &*found;
}

bool hasKey(const Json &object, std::string_view key) { return field(object, key) != nullptr; }

std::optional<std::string> stringField(const Json &object, std::string_view key) {
  const Json *value = field(object, key);
  if (!value || !value->is_string()) return std::nullopt;
  return value->get<std::string>();
}

bool isStringArray(const Json &value) {
  if (!value.is_array()) return false;
  for (const auto &item : value) {
    if (!item.is_string()) return false;
  }
  return true;
}

std::optional<Json> stringRecord(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  for (auto it = value.begin(); it != value.end(); ++it) {
    if (!it.value().is_string()) return std::nullopt;
  }
  return std::optional<Json>(value);
}

std::optional<Json> normalizeCredentials(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  const auto accessKeyId = stringField(value, "accessKeyId");
  const auto secretAccessKey = stringField(value, "secretAccessKey");
  if (!accessKeyId || !secretAccessKey) return std::nullopt;
  Json out = Json::object();
  out["accessKeyId"] = *accessKeyId;
  out["secretAccessKey"] = *secretAccessKey;
  if (const auto sessionToken = stringField(value, "sessionToken")) out["sessionToken"] = *sessionToken;
  if (const auto region = stringField(value, "region")) out["region"] = *region;
  return out;
}

std::optional<Json> normalizeReasoningConfig(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  Json out = Json::object();
  for (const auto key : {"type", "display", "maxReasoningEffort"}) {
    if (const auto text = stringField(value, key)) out[key] = *text;
  }
  if (const Json *budget = field(value, "budgetTokens"); budget && budget->is_number()) {
    out["budgetTokens"] = *budget;
  }
  return out;
}

std::optional<Json> normalizeAdditionalModelRequestFields(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  Json out = Json::object();
  for (auto it = value.begin(); it != value.end(); ++it) {
    const std::string &key = it.key();
    if (key == "anthropic_beta") {
      if (isStringArray(it.value())) out[key] = it.value();
    } else if (key == "output_config" || key == "reasoning") {
      if (it.value().is_object()) out[key] = it.value();
    } else {
      out[key] = it.value();
    }
  }
  return out;
}

// Mirrors the lenient Legacy schema decode: known fields with invalid types are
// dropped rather than forwarded, while unknown keys remain arbitrary settings.
Json decodeLegacy(const Json &raw) {
  if (!raw.is_object()) return Json::object();
  Json out = Json::object();
  for (auto it = raw.begin(); it != raw.end(); ++it) {
    const std::string &key = it.key();
    const Json &value = it.value();
    if (key == "apiKey" || key == "baseURL" || key == "bearerToken" || key == "endpoint" || key == "region" ||
        key == "accessKeyId" || key == "secretAccessKey" || key == "sessionToken" || key == "serviceTier" ||
        key == "appName" || key == "appUrl") {
      if (value.is_string()) out[key] = value;
    } else if (key == "useCompletionUrls") {
      if (value.is_boolean()) out[key] = value;
    } else if (key == "auth") {
      if (value.is_string() && (value.get<std::string>() == "bearer" || value.get<std::string>() == "sigv4")) {
        out[key] = value;
      }
    } else if (key == "headers" || key == "api_keys") {
      if (const auto record = stringRecord(value)) out[key] = *record;
    } else if (key == "extraBody") {
      if (value.is_object()) out[key] = value;
    } else if (key == "credentials") {
      if (const auto credentials = normalizeCredentials(value)) out[key] = *credentials;
    } else if (key == "anthropicBeta") {
      if (isStringArray(value)) out[key] = value;
    } else if (key == "reasoningConfig") {
      if (const auto config = normalizeReasoningConfig(value)) out[key] = *config;
    } else if (key == "additionalModelRequestFields") {
      if (const auto fields = normalizeAdditionalModelRequestFields(value)) out[key] = *fields;
    } else {
      out[key] = value;
    }
  }
  return out;
}

std::optional<std::map<std::string, std::string>> toHeaderMap(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  std::map<std::string, std::string> out;
  for (auto it = value.begin(); it != value.end(); ++it) {
    if (!it.value().is_string()) return std::nullopt;
    out[it.key()] = it.value().get<std::string>();
  }
  return out;
}

std::string lowerAscii(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

std::string replaceAll(std::string text, std::string_view from, std::string_view to) {
  if (from.empty()) return text;
  std::size_t position = 0;
  while ((position = text.find(from, position)) != std::string::npos) {
    text.replace(position, from.size(), to);
    position += to.size();
  }
  return text;
}

std::map<std::string, std::string> protocols(const std::string &name) {
  const std::string base = "@opencode/ai/providers/" + name;
  return {
      {"@ai-sdk/openai-compatible", base + "/chat"},
      {"@ai-sdk/anthropic", base + "/messages"},
      {"@ai-sdk/openai", base + "/responses"},
  };
}

const std::map<std::string, std::string> &sdkPackages() {
  static const std::map<std::string, std::string> packages = {
      {"@ai-sdk/amazon-bedrock", "@opencode/ai/providers/amazon-bedrock"},
      {"@ai-sdk/alibaba", "@opencode/ai/providers/alibaba/chat"},
      {"@ai-sdk/anthropic", "@opencode/ai/providers/anthropic"},
      {"@ai-sdk/azure", "@opencode/ai/providers/azure/responses"},
      {"@ai-sdk/cerebras", "@opencode/ai/providers/cerebras"},
      {"@ai-sdk/cohere", "@opencode/ai/providers/cohere"},
      {"@ai-sdk/deepinfra", "@opencode/ai/providers/deepinfra"},
      {"@ai-sdk/google", "@opencode/ai/providers/google"},
      {"@ai-sdk/google-vertex", "@opencode/ai/providers/google-vertex"},
      {"@ai-sdk/google-vertex/anthropic", "@opencode/ai/providers/google-vertex/messages"},
      {"@ai-sdk/groq", "@opencode/ai/providers/groq"},
      {"@ai-sdk/mistral", "@opencode/ai/providers/mistral"},
      {"@ai-sdk/openai", "@opencode/ai/providers/openai"},
      {"@ai-sdk/openai-compatible", "@opencode/ai/providers/openai-compatible"},
      {"@ai-sdk/togetherai", "@opencode/ai/providers/togetherai"},
      {"@ai-sdk/xai", "@opencode/ai/providers/xai"},
      {"@ai-sdk/gateway", "@opencode/ai/providers/vercel-ai-gateway"},
      {"@openrouter/ai-sdk-provider", "@opencode/ai/providers/openrouter"},
      {"ai-gateway-provider", "@opencode/ai/providers/cloudflare-ai-gateway"},
      {"venice-ai-sdk-provider", "@opencode/ai/providers/venice"},
  };
  return packages;
}

const std::map<std::string, std::map<std::string, std::string>> &hosts() {
  static const std::map<std::string, std::map<std::string, std::string>> table = [] {
    std::map<std::string, std::map<std::string, std::string>> out;
    const auto alibaba = protocols("alibaba");
    for (const auto *name : {"alibaba", "alibaba-cn", "alibaba-coding-plan", "alibaba-coding-plan-cn",
                             "alibaba-token-plan", "alibaba-token-plan-cn"}) {
      out[name] = alibaba;
    }
    out["baseten"] = {{"@ai-sdk/openai-compatible", "@opencode/ai/providers/baseten"}};
    out["cloudflare-ai-gateway"] = {
        {"@ai-sdk/anthropic", "@opencode/ai/providers/cloudflare-ai-gateway"},
        {"@ai-sdk/openai", "@opencode/ai/providers/cloudflare-ai-gateway"},
        {"@ai-sdk/openai-compatible", "@opencode/ai/providers/cloudflare-ai-gateway"},
        {"ai-gateway-provider", "@opencode/ai/providers/cloudflare-ai-gateway"},
    };
    out["cohere"] = {{"@ai-sdk/openai-compatible", "@opencode/ai/providers/cohere/chat"}};
    out["cloudflare-workers-ai"] = {
        {"@ai-sdk/openai-compatible", "@opencode/ai/providers/cloudflare-workers-ai"}};
    out["deepseek"] = {{"@ai-sdk/openai-compatible", "@opencode/ai/providers/deepseek"}};
    out["digitalocean"] = {{"@ai-sdk/openai-compatible", "@opencode/ai/providers/digitalocean"}};
    out["fireworks-ai"] = {{"@ai-sdk/openai-compatible", "@opencode/ai/providers/fireworks"}};
    out["google-vertex"] = {
        {"@ai-sdk/openai-compatible", "@opencode/ai/providers/google-vertex/chat"},
        {"@ai-sdk/mistral", "@opencode/ai/providers/google-vertex/mistral"},
    };
    out["kimi-for-coding"] = protocols("moonshot");
    out["meta"] = protocols("meta");
    const auto minimax = protocols("minimax");
    for (const auto *name : {"minimax", "minimax-cn", "minimax-coding-plan", "minimax-cn-coding-plan"}) {
      out[name] = minimax;
    }
    const auto moonshot = protocols("moonshot");
    out["moonshotai"] = moonshot;
    out["moonshotai-cn"] = moonshot;
    out["zai"] = {{"@ai-sdk/openai-compatible", "@opencode/ai/providers/zai/chat"}};
    out["zai-coding-plan"] = protocols("zai-coding-plan");
    out["zhipuai"] = {{"@ai-sdk/openai-compatible", "@opencode/ai/providers/zai/chat"}};
    out["zhipuai-coding-plan"] = protocols("zai-coding-plan");
    return out;
  }();
  return table;
}

const std::map<std::string, std::string> &legacyVertex() {
  static const std::map<std::string, std::string> table = {
      {"@opencode/ai/providers/google-vertex-chat", "@opencode/ai/providers/google-vertex/chat"},
      {"@opencode/ai/providers/google-vertex-responses", "@opencode/ai/providers/google-vertex/responses"},
      {"@opencode/ai/providers/google-vertex-interactions", "@opencode/ai/providers/google-vertex/interactions"},
      {"@opencode/ai/providers/google-vertex-mistral", "@opencode/ai/providers/google-vertex/mistral"},
  };
  return table;
}

bool azureChat(const Context &context) {
  if (context.shape && *context.shape == Shape::completions) return true;
  if (context.settings) {
    const Json *value = field(*context.settings, "useCompletionUrls");
    if (value && value->is_boolean() && value->get<bool>()) return true;
  }
  return false;
}

std::string mantle(const std::optional<std::string> &modelID) {
  const std::string base = "@opencode/ai/providers/amazon-bedrock/mantle";
  if (!modelID) return base;
  if (modelID->find("anthropic.") != std::string::npos) return base + "/messages";
  return base + (modelID->find("gpt-oss") != std::string::npos ? "/chat" : "/responses");
}

std::optional<std::string> resolve(const std::string &specifier, const Context &context,
                                   const std::set<std::string> &builtins) {
  const std::string npm = packageName(specifier);
  const auto host = hosts().find(context.providerID);
  const bool hostMatch = host != hosts().end() && host->second.contains(npm);
  if (isAISDK(specifier) || sdkPackages().contains(npm) || hostMatch) return native(npm, context);
  if (npm == "@opencode/ai/providers/amazon-bedrock/mantle" ||
      npm == "@opencode/ai/providers/amazon-bedrock-mantle") {
    return mantle(context.modelID);
  }
  if (const auto legacy = legacyVertex().find(npm); legacy != legacyVertex().end()) return legacy->second;
  if ((npm == "@opencode/ai/providers/azure" || npm == "@opencode/ai/providers/azure/responses") &&
      azureChat(context)) {
    return "@opencode/ai/providers/azure/chat";
  }
  if (builtins.contains(npm)) return npm;
  return std::nullopt;
}

const std::vector<std::string> &bedrockKeys() {
  static const std::vector<std::string> keys = {
      "bearerToken", "endpoint",       "credentials", "credentialProvider",
      "accessKeyId", "secretAccessKey", "sessionToken",
  };
  return keys;
}

const std::vector<std::string> &converseKeys() {
  static const std::vector<std::string> keys = {
      "additionalModelRequestFields", "reasoningConfig", "anthropicBeta", "serviceTier",
  };
  return keys;
}

Json bedrockSettings(const Json &settings, bool converse) {
  std::optional<std::string> region = stringField(settings, "region");
  const Json *declaredCredentials = nullptr;
  if (const Json *credentials = field(settings, "credentials"); credentials && credentials->is_object()) {
    declaredCredentials = credentials;
    if (!region) region = stringField(*credentials, "region");
  }
  const Json &credentials = declaredCredentials ? *declaredCredentials : settings;

  std::optional<std::string> baseURL = stringField(settings, "baseURL");
  if (!baseURL) baseURL = stringField(settings, "endpoint");

  Json out = settings;
  for (const auto &key : bedrockKeys()) out.erase(key);
  if (converse) {
    for (const auto &key : converseKeys()) out.erase(key);
  }

  if (baseURL) {
    out["baseURL"] = region ? replaceAll(*baseURL, "${AWS_REGION}", *region) : *baseURL;
  }
  if (!hasKey(settings, "apiKey")) {
    if (const auto bearer = stringField(settings, "bearerToken")) out["apiKey"] = *bearer;
  }
  const auto accessKeyId = stringField(credentials, "accessKeyId");
  const auto secretAccessKey = stringField(credentials, "secretAccessKey");
  if (accessKeyId && secretAccessKey) {
    Json rebuilt = Json::object();
    if (region) rebuilt["region"] = *region;
    rebuilt["accessKeyId"] = *accessKeyId;
    rebuilt["secretAccessKey"] = *secretAccessKey;
    if (const auto sessionToken = stringField(credentials, "sessionToken")) rebuilt["sessionToken"] = *sessionToken;
    out["credentials"] = rebuilt;
  }
  return out;
}

std::optional<Json> bedrockThinking(const std::optional<std::string> &modelID, const Json &settings) {
  if (!modelID || modelID->find("anthropic") == std::string::npos) return std::nullopt;
  const Json *reasoning = field(settings, "reasoningConfig");
  if (!reasoning || !reasoning->is_object()) return std::nullopt;
  const auto type = stringField(*reasoning, "type");
  if (!type || *type != "enabled") return std::nullopt;
  const Json *budget = field(*reasoning, "budgetTokens");
  if (!budget || !budget->is_number()) return std::nullopt;
  return Json{{"type", "enabled"}, {"budgetTokens", *budget}};
}

Json mergeRecords(const Json &base, const Json &overlay) {
  if (!base.is_object() || !overlay.is_object()) return overlay;
  Json out = base;
  for (auto it = overlay.begin(); it != overlay.end(); ++it) {
    const std::string &key = it.key();
    const Json &right = it.value();
    const auto left = out.find(key);
    if (left != out.end() && left->is_object() && right.is_object()) {
      *left = mergeRecords(*left, right);
    } else {
      out[key] = right;
    }
  }
  return out;
}

std::optional<Json> bedrockRequest(const std::optional<std::string> &modelID, const Json &settings) {
  Json additional = Json::object();
  if (const Json *fields = field(settings, "additionalModelRequestFields"); fields && fields->is_object()) {
    additional = *fields;
  }
  std::optional<std::string> effort;
  std::optional<std::string> type;
  std::optional<std::string> display;
  const Json *budget = nullptr;
  if (const Json *reasoning = field(settings, "reasoningConfig"); reasoning && reasoning->is_object()) {
    effort = stringField(*reasoning, "maxReasoningEffort");
    type = stringField(*reasoning, "type");
    display = stringField(*reasoning, "display");
    budget = field(*reasoning, "budgetTokens");
  }
  const bool anthropic = modelID && modelID->find("anthropic") != std::string::npos;
  const bool openai = modelID && modelID->find("openai.") != std::string::npos;
  const bool harmony = modelID && modelID->find("openai.gpt-oss") != std::string::npos;

  Json overlay = Json::object();
  if (const Json *betas = field(settings, "anthropicBeta");
      betas && betas->is_array() && !betas->empty()) {
    Json combined = Json::array();
    if (const Json *existing = field(additional, "anthropic_beta"); existing && existing->is_array()) {
      for (const auto &item : *existing) combined.push_back(item);
    }
    for (const auto &item : *betas) combined.push_back(item);
    overlay["anthropic_beta"] = combined;
  }
  if (anthropic && type && *type == "adaptive") {
    Json thinking = Json::object();
    thinking["type"] = "adaptive";
    if (display) thinking["display"] = *display;
    overlay["thinking"] = thinking;
  }
  if (anthropic && effort) {
    Json outputConfig = Json::object();
    if (const Json *existing = field(additional, "output_config"); existing && existing->is_object()) {
      outputConfig = *existing;
    }
    outputConfig["effort"] = *effort;
    overlay["output_config"] = outputConfig;
  }
  if (!anthropic && openai && harmony && effort) {
    overlay["reasoning_effort"] = *effort;
  }
  if (!anthropic && openai && !harmony && effort) {
    Json reasoning = Json::object();
    if (const Json *existing = field(additional, "reasoning"); existing && existing->is_object()) {
      reasoning = *existing;
    }
    reasoning["effort"] = *effort;
    overlay["reasoning"] = reasoning;
  }
  if (!anthropic && !openai && effort) {
    Json reasoningConfig = Json::object();
    if (type && *type != "adaptive") reasoningConfig["type"] = *type;
    if (budget && budget->is_number()) reasoningConfig["budgetTokens"] = *budget;
    reasoningConfig["maxReasoningEffort"] = *effort;
    overlay["reasoningConfig"] = reasoningConfig;
  }

  const Json fields = mergeRecords(additional, overlay);
  Json body = Json::object();
  if (!fields.empty()) body["additionalModelRequestFields"] = fields;
  if (const auto serviceTier = stringField(settings, "serviceTier")) {
    body["serviceTier"] = Json{{"type", *serviceTier}};
  }
  if (body.empty()) return std::nullopt;
  return body;
}

std::optional<std::map<std::string, std::string>> openRouterRequest(const Json &settings) {
  std::map<std::string, std::string> generated;
  if (const auto appName = stringField(settings, "appName")) generated["X-OpenRouter-Title"] = *appName;
  if (const auto appUrl = stringField(settings, "appUrl")) generated["HTTP-Referer"] = *appUrl;
  if (const Json *keys = field(settings, "api_keys"); keys && keys->is_object() && !keys->empty()) {
    generated["X-Provider-API-Keys"] = keys->dump();
  }
  std::optional<std::map<std::string, std::string>> overlay;
  if (const Json *headers = field(settings, "headers"); headers && headers->is_object()) {
    overlay = toHeaderMap(*headers);
  }
  auto merged = mergeHeaders(generated, overlay);
  if (!merged || merged->empty()) return std::nullopt;
  return merged;
}

struct Overlay {
  Json settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<Json> body;
};

Overlay options(const std::string &replacement, const std::optional<std::string> &modelID, const Json &settings) {
  const bool converse = replacement == "@opencode/ai/providers/amazon-bedrock" && modelID.has_value();
  Json kept = settings;
  for (const auto *key : {"headers", "extraBody", "useCompletionUrls", "appName", "appUrl", "api_keys", "compatibility"}) {
    kept.erase(key);
  }
  std::optional<Json> thinking;
  if (converse) thinking = bedrockThinking(modelID, settings);
  Json translated =
      replacement.starts_with("@opencode/ai/providers/amazon-bedrock") ? bedrockSettings(kept, converse) : kept;
  if (thinking) translated["thinking"] = *thinking;

  Overlay out{std::move(translated), std::nullopt, std::nullopt};
  if (const Json *headers = field(settings, "headers"); headers && headers->is_object()) {
    out.headers = toHeaderMap(*headers);
  }
  if (const Json *extraBody = field(settings, "extraBody"); extraBody && extraBody->is_object()) {
    out.body = std::optional<Json>(*extraBody);
  }
  if (converse) {
    if (auto body = bedrockRequest(modelID, settings)) out.body = std::move(body);
  }
  if (replacement == "@opencode/ai/providers/openrouter") {
    if (auto headers = openRouterRequest(settings)) out.headers = std::move(headers);
  }
  return out;
}

struct OptionEntry {
  enum class Kind { Direct, Function, Wire, Null } kind = Kind::Null;
  std::string name;
};

const std::map<std::string, OptionEntry> &optionTable() {
  static const std::map<std::string, OptionEntry> table = {
      {"reasoningEffort", {OptionEntry::Kind::Direct, "reasoningEffort"}},
      {"reasoningSummary", {OptionEntry::Kind::Direct, "reasoningSummary"}},
      {"textVerbosity", {OptionEntry::Kind::Direct, "textVerbosity"}},
      {"parallelToolCalls", {OptionEntry::Kind::Direct, "parallelToolCalls"}},
      {"promptCacheKey", {OptionEntry::Kind::Direct, "promptCacheKey"}},
      {"promptCacheRetention", {OptionEntry::Kind::Direct, "promptCacheRetention"}},
      {"safetyIdentifier", {OptionEntry::Kind::Direct, "safetyIdentifier"}},
      {"maxToolCalls", {OptionEntry::Kind::Direct, "maxToolCalls"}},
      {"topLogprobs", {OptionEntry::Kind::Direct, "topLogprobs"}},
      {"previousResponseId", {OptionEntry::Kind::Direct, "previousResponseId"}},
      {"maxCompletionTokens", {OptionEntry::Kind::Direct, "maxCompletionTokens"}},
      {"logprobs", {OptionEntry::Kind::Wire, "logprobs"}},
      {"logitBias", {OptionEntry::Kind::Null, ""}},
      {"systemMessageMode", {OptionEntry::Kind::Null, ""}},
      {"forceReasoning", {OptionEntry::Kind::Null, ""}},
      {"effort", {OptionEntry::Kind::Direct, "effort"}},
      {"cacheControl", {OptionEntry::Kind::Direct, "cacheControl"}},
      {"contextManagement", {OptionEntry::Kind::Direct, "contextManagement"}},
      {"disableParallelToolUse", {OptionEntry::Kind::Function, "disableParallelToolUse"}},
      {"sendReasoning", {OptionEntry::Kind::Null, ""}},
      {"structuredOutputMode", {OptionEntry::Kind::Null, ""}},
      {"toolStreaming", {OptionEntry::Kind::Null, ""}},
      {"thinkingConfig", {OptionEntry::Kind::Wire, "thinkingConfig"}},
      {"threshold", {OptionEntry::Kind::Null, ""}},
      {"retrievalConfig", {OptionEntry::Kind::Null, ""}},
      {"safePrompt", {OptionEntry::Kind::Direct, "safePrompt"}},
      {"documentImageLimit", {OptionEntry::Kind::Direct, "documentImageLimit"}},
      {"documentPageLimit", {OptionEntry::Kind::Direct, "documentPageLimit"}},
      {"reasoningFormat", {OptionEntry::Kind::Function, "reasoningFormat"}},
      {"enableThinking", {OptionEntry::Kind::Direct, "enableThinking"}},
      {"thinkingBudget", {OptionEntry::Kind::Direct, "thinkingBudget"}},
      {"searchParameters", {OptionEntry::Kind::Null, ""}},
      {"extraBody", {OptionEntry::Kind::Null, ""}},
      {"includeUsage", {OptionEntry::Kind::Null, ""}},
      {"name", {OptionEntry::Kind::Null, ""}},
      {"strictJsonSchema", {OptionEntry::Kind::Null, ""}},
      {"structuredOutputs", {OptionEntry::Kind::Null, ""}},
      {"supportsStructuredOutputs", {OptionEntry::Kind::Null, ""}},
  };
  return table;
}

std::map<std::string, Json> mappedOption(const std::string &key, const OptionEntry &entry, const Json &value) {
  std::map<std::string, Json> out;
  if (entry.kind == OptionEntry::Kind::Direct) {
    out[entry.name] = value;
    return out;
  }
  if (entry.kind == OptionEntry::Kind::Function) {
    if (key == "disableParallelToolUse") {
      if (value.is_boolean()) out["parallelToolCalls"] = !value.get<bool>();
    } else if (key == "reasoningFormat") {
      if (value.is_string()) {
        const auto format = value.get<std::string>();
        if (format == "parsed") out["includeReasoning"] = true;
        else if (format == "hidden") out["includeReasoning"] = false;
      }
    }
    return out;
  }
  if (entry.kind == OptionEntry::Kind::Wire) {
    if (key == "logprobs") {
      if (value.is_number()) out["topLogprobs"] = value;
    } else if (key == "thinkingConfig") {
      out["thinkingConfig"] = value;
      if (value.is_object()) {
        if (const auto level = field(value, "thinkingLevel")) out["thinkingLevel"] = *level;
        const Json *includeThoughts = field(value, "includeThoughts");
        if (includeThoughts && includeThoughts->is_boolean()) {
          out["thinkingSummaries"] = includeThoughts->get<bool>() ? "auto" : "none";
        }
      }
    }
  }
  return out;
}

}  // namespace

const std::vector<std::string> &sapAiCorePackages() {
  static const std::vector<std::string> packages = {
      "@jerome-benoit/sap-ai-provider-v2",
      "@jerome-benoit/sap-ai-provider",
  };
  return packages;
}

bool isAISDK(const std::optional<std::string> &value) { return value && isAISDK(*value); }

bool isAISDK(const std::string &value) { return value.starts_with(AISDK_PREFIX); }

std::string aisdk(const std::string &value) { return isAISDK(value) ? value : std::string(AISDK_PREFIX) + value; }

std::string packageName(const std::string &value) {
  if (value.starts_with("@opencode-ai/ai/")) {
    return replaceAll(value, "@opencode-ai/", "@opencode/");
  }
  if (!isAISDK(value)) return value;
  return value.substr(AISDK_PREFIX.size());
}

std::optional<std::string> packageName(const std::optional<std::string> &value) {
  if (!value) return std::nullopt;
  return packageName(*value);
}

std::optional<Json> mergeOverlay(const std::optional<Json> &base, const std::optional<Json> &overlay) {
  if (!base) {
    if (!overlay) return std::nullopt;
    return std::optional<Json>(*overlay);
  }
  if (!overlay) return std::optional<Json>(*base);
  return std::optional<Json>(mergeRecords(*base, *overlay));
}

std::optional<std::map<std::string, std::string>> mergeHeaders(
    const std::optional<std::map<std::string, std::string>> &base,
    const std::optional<std::map<std::string, std::string>> &overlay) {
  if (!base) return overlay;
  if (!overlay) return base;
  std::vector<std::pair<std::string, std::string>> entries;
  std::map<std::string, std::size_t> index;
  const auto apply = [&](const std::map<std::string, std::string> &headers) {
    for (const auto &[key, value] : headers) {
      const std::string lower = lowerAscii(key);
      const auto found = index.find(lower);
      if (found == index.end()) {
        index[lower] = entries.size();
        entries.emplace_back(key, value);
      } else {
        entries[found->second] = {key, value};
      }
    }
  };
  apply(*base);
  apply(*overlay);
  std::map<std::string, std::string> out;
  for (const auto &[key, value] : entries) out[key] = value;
  return out;
}

std::optional<std::string> native(const std::string &npm, const Context &context) {
  if (const auto host = hosts().find(context.providerID); host != hosts().end()) {
    if (const auto mapped = host->second.find(npm); mapped != host->second.end()) return mapped->second;
  }
  if (npm == "@ai-sdk/amazon-bedrock/mantle") return mantle(context.modelID);
  if (npm == "@ai-sdk/azure" && azureChat(context)) return "@opencode/ai/providers/azure/chat";
  if (const auto mapped = sdkPackages().find(npm); mapped != sdkPackages().end()) return mapped->second;
  return std::nullopt;
}

void rewrite(Target &target, const RewriteContext &input) {
  if (!input.specifier) return;
  const Json settings = decodeLegacy(target.settings.value_or(Json::object()));
  Context context{input.providerID, input.canonical, input.modelID, input.shape, std::optional<Json>(settings)};
  const auto replacement = resolve(*input.specifier, context, input.builtins);
  if (!replacement) return;

  const Overlay translated = options(*replacement, input.modelID, settings);
  if (target.package.has_value() || *replacement != *input.specifier) target.package = *replacement;

  Json identity = Json::object();
  if (*replacement == "@opencode/ai/providers/openai-compatible" &&
      !input.builtins.contains(*input.specifier)) {
    identity["provider"] = input.canonical.value_or(input.providerID);
  }
  if (target.settings.has_value()) {
    Json merged = translated.settings;
    for (auto it = identity.begin(); it != identity.end(); ++it) merged[it.key()] = it.value();
    target.settings = std::optional<Json>(std::move(merged));
  }
  target.headers = mergeHeaders(translated.headers, target.headers);
  target.body = mergeOverlay(translated.body, target.body);

  if (target.variants.has_value()) {
    std::vector<Variant> rewritten;
    rewritten.reserve(target.variants->size());
    for (const auto &variant : *target.variants) {
      const Json variantSettings = decodeLegacy(variant.settings.value_or(Json::object()));
      const Overlay overlay = options(*replacement, input.modelID, variantSettings);
      Variant next;
      next.id = variant.id;
      if (variant.settings.has_value()) next.settings = overlay.settings;
      next.headers = mergeHeaders(overlay.headers, variant.headers);
      next.body = mergeOverlay(overlay.body, variant.body);
      rewritten.push_back(std::move(next));
    }
    target.variants = std::move(rewritten);
  }
}

const std::vector<std::string> &sdkSettings() {
  static const std::vector<std::string> settings = {
      "logitBias",        "systemMessageMode",    "forceReasoning",   "sendReasoning",
      "structuredOutputMode", "toolStreaming",    "threshold",        "retrievalConfig",
      "searchParameters", "extraBody",            "includeUsage",     "name",
      "strictJsonSchema", "structuredOutputs",    "supportsStructuredOutputs",
  };
  return settings;
}

Json nativeOptions(const Json &native, const std::vector<std::string> &typed) {
  const std::set<std::string> typedSet(typed.begin(), typed.end());
  const auto typedOptions = [&](const std::string &key, const Json &value, const OptionEntry &entry) {
    std::vector<std::pair<std::string, Json>> out;
    if (entry.kind == OptionEntry::Kind::Null) return out;
    const auto mapped = mappedOption(key, entry, value);
    for (const auto &[name, mappedValue] : mapped) {
      if (typedSet.contains(name)) out.emplace_back(name, mappedValue);
    }
    return out;
  };

  std::vector<std::pair<std::string, Json>> nonDirect;
  std::vector<std::pair<std::string, Json>> direct;
  std::vector<std::pair<std::string, Json>> asWritten;
  if (native.is_object()) {
    for (auto it = native.begin(); it != native.end(); ++it) {
      const std::string &key = it.key();
      const auto found = optionTable().find(key);
      if (found == optionTable().end()) {
        asWritten.emplace_back(key, it.value());
        continue;
      }
      const OptionEntry &entry = found->second;
      const auto mapped = typedOptions(key, it.value(), entry);
      if (entry.kind == OptionEntry::Kind::Direct) {
        for (const auto &item : mapped) direct.push_back(item);
      } else if (entry.kind == OptionEntry::Kind::Wire) {
        if (mapped.empty()) asWritten.emplace_back(key, it.value());
        else {
          for (const auto &item : mapped) nonDirect.push_back(item);
        }
      } else if (entry.kind == OptionEntry::Kind::Function) {
        for (const auto &item : mapped) nonDirect.push_back(item);
      }
    }
  }

  Json out = Json::object();
  for (const auto *group : {&nonDirect, &direct, &asWritten}) {
    for (const auto &[key, value] : *group) out[key] = value;
  }
  return out;
}

}  // namespace lazycode::ai::aisdk_native
