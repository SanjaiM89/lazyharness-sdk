#include "schema/v1/config_migrate.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "util/config_provider_options.hpp"

namespace lazycode::schema::config_migrate_v1 {

namespace {

namespace cfg = lazycode::schema::config;
namespace options_v1 = lazycode::util::config_provider_options;

constexpr std::string_view aisdkPrefix = "aisdk:";
constexpr std::string_view legacyScope = "@opencode-ai/ai/";
constexpr std::string_view currentScope = "@opencode/ai/";

bool jsTruthy(const Json &value) {
  if (value.is_null()) return false;
  if (value.is_boolean()) return value.get<bool>();
  if (value.is_number()) return value.get<double>() != 0;
  if (value.is_string()) return !value.get<std::string>().empty();
  return true;
}

std::string packageName(const std::string &value) {
  if (value.starts_with(legacyScope)) return std::string(currentScope) + value.substr(legacyScope.size());
  if (value.starts_with(aisdkPrefix)) return value.substr(aisdkPrefix.size());
  return value;
}

std::string aisdk(const std::string &value) {
  return value.starts_with(aisdkPrefix) ? value : std::string(aisdkPrefix) + value;
}

Json optionsToJson(const config_provider_v1::Options &options) {
  Json out = Json::object();
  if (options.apiKey) out["apiKey"] = *options.apiKey;
  if (options.baseURL) out["baseURL"] = *options.baseURL;
  if (options.enterpriseUrl) out["enterpriseUrl"] = *options.enterpriseUrl;
  if (options.setCacheKey) out["setCacheKey"] = *options.setCacheKey;
  if (options.timeout) out["timeout"] = encodeValue(*options.timeout);
  if (options.headerTimeout) out["headerTimeout"] = encodeValue(*options.headerTimeout);
  if (options.chunkTimeout) out["chunkTimeout"] = *options.chunkTimeout;
  for (const auto &[key, value] : options.rest) out[key] = value;
  return out;
}

Json mapToJson(const std::map<std::string, Json> &values) {
  Json out = Json::object();
  for (const auto &[key, value] : values) out[key] = value;
  return out;
}

bool blockBindingDisabled(const Json &options) {
  const auto disabled = [](const Json &nested) {
    if (!nested.is_object()) return false;
    const auto found = nested.find("blockBinding");
    return found != nested.end() && found->is_boolean() && !found->get<bool>();
  };
  if (const auto found = options.find("thinking"); found != options.end() && disabled(*found)) return true;
  if (const auto found = options.find("reasoningConfig"); found != options.end() && disabled(*found)) return true;
  return false;
}

int64_t safeTruncate(double value) {
  constexpr double minSafe = -9007199254740991.0;
  constexpr double maxSafe = 9007199254740991.0;
  const double truncated = std::trunc(value);
  const double clamped = std::max(minSafe, std::min(maxSafe, truncated));
  return static_cast<int64_t>(clamped);
}

struct SplitResult {
  Json settings = Json::object();
  std::optional<Json> body;
};

SplitResult splitOptions(const Json &options, bool compatible) {
  if (compatible) {
    auto split = options_v1::compatibleModel(options);
    SplitResult out;
    out.settings = std::move(split.settings);
    out.body = std::move(split.body);
    return out;
  }
  SplitResult out;
  out.settings = options_v1::model(options);
  return out;
}

cfg::provider::ModelConfig migrateModelImpl(const config_provider_v1::Model &info,
                                            const std::optional<std::string> &npm) {
  const bool disableThinkingBlockBinding =
      info.options && !info.options->empty() && blockBindingDisabled(mapToJson(*info.options));
  std::optional<Json> options;
  if (info.options) {
    Json raw = mapToJson(*info.options);
    if (disableThinkingBlockBinding) {
      for (const char *key : {"thinking", "reasoningConfig"}) {
        const auto found = raw.find(key);
        if (found == raw.end() || !found->is_object()) continue;
        const auto binding = found->find("blockBinding");
        if (binding == found->end() || !binding->is_boolean() || binding->get<bool>()) continue;
        Json rest = Json::object();
        for (const auto &[nestedKey, nestedValue] : found->items()) {
          if (nestedKey == "blockBinding") continue;
          rest[nestedKey] = nestedValue;
        }
        if (!rest.empty()) {
          raw[key] = std::move(rest);
        } else {
          raw.erase(key);
        }
      }
    }
    options = std::move(raw);
  }

  const std::optional<std::string> providerNpm =
      info.provider && info.provider->npm ? info.provider->npm : npm;
  const bool compatible = providerNpm && *providerNpm == "@ai-sdk/openai-compatible";
  const std::optional<SplitResult> migrated =
      options ? std::optional<SplitResult>(splitOptions(*options, compatible)) : std::nullopt;

  cfg::provider::ModelConfig out;
  out.modelID = info.id;
  out.family = info.family;
  out.name = info.name;

  std::optional<model_compatibility::Compatibility> compatibility;
  if (info.interleaved) {
    if (const auto *field = std::get_if<std::string>(&*info.interleaved)) {
      compatibility = model_compatibility::Compatibility{};
      compatibility->reasoningField = *field;
    } else if (const auto *named = std::get_if<config_provider_v1::InterleavedField>(&*info.interleaved)) {
      compatibility = model_compatibility::Compatibility{};
      compatibility->reasoningField = named->field;
    }
  }
  if (disableThinkingBlockBinding) {
    if (!compatibility) compatibility = model_compatibility::Compatibility{};
    compatibility->supportsThinkingBlockBinding = false;
  }
  out.compatibility = compatibility;

  if (info.provider && info.provider->npm) out.package = packageSpecifier(*info.provider->npm);

  if (migrated) {
    out.settings = decodeValue<cfg::provider::ModelSettings>(migrated->settings);
    if (migrated->body) out.body = decodeValue<std::map<std::string, Json>>(*migrated->body);
  }
  if (info.provider && info.provider->api) {
    cfg::provider::ModelSettings settings = out.settings.value_or(cfg::provider::ModelSettings{});
    settings.rest["baseURL"] = *info.provider->api;
    out.settings = std::move(settings);
  }

  if (info.tool_call || (info.modalities && (info.modalities->input || info.modalities->output))) {
    cfg::provider::Capabilities capabilities;
    capabilities.tools = info.tool_call;
    if (info.modalities && info.modalities->input) {
      std::vector<std::string> input;
      for (const auto modality : *info.modalities->input) input.emplace_back(toString(modality));
      capabilities.input = std::move(input);
    }
    if (info.modalities && info.modalities->output) {
      std::vector<std::string> output;
      for (const auto modality : *info.modalities->output) output.emplace_back(toString(modality));
      capabilities.output = std::move(output);
    }
    out.capabilities = std::move(capabilities);
  }

  out.headers = info.headers;

  if (info.variants) {
    std::vector<cfg::provider::VariantConfig> variants;
    for (const auto &[id, variant] : *info.variants) {
      SplitResult split = splitOptions(mapToJson(variant.rest), compatible);
      cfg::provider::VariantConfig item;
      item.id = id;
      item.settings = decodeValue<cfg::provider::VariantSettings>(split.settings);
      if (split.body) item.body = decodeValue<std::map<std::string, Json>>(*split.body);
      variants.push_back(std::move(item));
    }
    out.variants = std::move(variants);
  }

  if (info.cost) {
    std::vector<cfg::provider::Cost> costs;
    cfg::provider::Cost base;
    base.input = info.cost->input;
    base.output = info.cost->output;
    cfg::provider::Cache cache;
    cache.read = info.cost->cache_read;
    cache.write = info.cost->cache_write;
    base.cache = cache;
    costs.push_back(base);
    if (info.cost->context_over_200k) {
      cfg::provider::Cost tier;
      tier.tier = cfg::provider::CostTier{.size = 200000};
      tier.input = info.cost->context_over_200k->input;
      tier.output = info.cost->context_over_200k->output;
      cfg::provider::Cache tierCache;
      tierCache.read = info.cost->context_over_200k->cache_read;
      tierCache.write = info.cost->context_over_200k->cache_write;
      tier.cache = tierCache;
      costs.push_back(tier);
    }
    out.cost = costs;
  }

  out.disabled = info.status && *info.status == config_provider_v1::ModelStatus::deprecated ? std::optional<bool>(true)
                                                                                              : std::nullopt;

  if (info.limit) {
    cfg::provider::Limit limit;
    if (info.limit->context) limit.context = safeTruncate(*info.limit->context);
    if (info.limit->input) limit.input = safeTruncate(*info.limit->input);
    if (info.limit->output) limit.output = safeTruncate(*info.limit->output);
    out.limit = limit;
  }
  return out;
}

cfg::provider::Info migrateStandardProvider(const config_provider_v1::Info &info) {
  cfg::provider::Info out;
  out.name = info.name;
  out.env = info.env;
  if (info.npm) out.package = packageSpecifier(*info.npm);

  const std::optional<bool> setCacheKey = info.options ? info.options->setCacheKey : std::nullopt;
  if (setCacheKey) {
    model_compatibility::ProviderCompatibility compatibility;
    compatibility.supportsPromptCacheKey = *setCacheKey;
    out.compatibility = compatibility;
  }

  std::optional<options_v1::ProviderResult> providerOptions;
  if (info.options) {
    Json raw = optionsToJson(*info.options);
    raw.erase("setCacheKey");
    raw.erase("enterpriseUrl");
    providerOptions = options_v1::provider(raw);
  }

  if (info.api) {
    Json settings = providerOptions ? providerOptions->settings : Json::object();
    const auto existing = settings.find("baseURL");
    if (existing == settings.end() || !jsTruthy(*existing)) settings["baseURL"] = *info.api;
    out.settings = decodeValue<cfg::provider::Settings>(settings);
  } else if (info.options) {
    out.settings = decodeValue<cfg::provider::Settings>(providerOptions->settings);
  }

  if (info.options) {
    if (providerOptions->headers) out.headers = decodeValue<std::map<std::string, std::string>>(*providerOptions->headers);
    if (providerOptions->body) out.body = decodeValue<std::map<std::string, Json>>(*providerOptions->body);
  }

  if (info.models) {
    std::map<std::string, cfg::provider::ModelConfig> models;
    for (const auto &[name, model] : *info.models) models.emplace(name, migrateModelImpl(model, info.npm));
    out.models = std::move(models);
  }
  return out;
}

cfg::provider::Info migrateAzureCognitiveServicesProvider(const config_provider_v1::Info &info) {
  cfg::provider::Info migrated = migrateStandardProvider(info);
  if (migrated.env) {
    std::vector<std::string> env;
    for (const std::string &name : *migrated.env) {
      if (name != "AZURE_COGNITIVE_SERVICES_RESOURCE_NAME") env.push_back(name);
    }
    migrated.env = std::move(env);
  }
  if (info.npm == "@ai-sdk/openai-compatible" && !info.api) {
    cfg::provider::Settings settings = migrated.settings.value_or(cfg::provider::Settings{});
    settings.rest["baseURL"] = "https://${AZURE_COGNITIVE_SERVICES_RESOURCE_NAME}.cognitiveservices.azure.com/openai";
    migrated.settings = std::move(settings);
  }
  return migrated;
}

cfg::provider::Info migrateGoogleVertexAnthropicProvider(const config_provider_v1::Info &info) {
  cfg::provider::Info migrated = migrateStandardProvider(info);
  const std::string package = migrated.package ? *migrated.package : aisdk("@ai-sdk/google-vertex/anthropic");
  migrated.package = std::nullopt;
  if (migrated.models) {
    for (auto &[name, model] : *migrated.models) {
      if (!model.package) model.package = package;
    }
  }
  return migrated;
}

}  // namespace

std::string renamedTool(const std::string &action) {
  if (action == "experimental_image_generate") return "generate_image";
  if (action == "experimental_video_generate") return "generate_video";
  return action;
}

std::string normalizeAction(const std::string &action) {
  if (action == "write" || action == "patch" || action == "apply_patch") return "edit";
  if (action == "task") return "subagent";
  if (action == "bash") return "shell";
  return renamedTool(action);
}

std::optional<std::vector<permission::Rule>> permissions(const std::optional<config_permission_v1::Info> &info) {
  if (!info) return std::nullopt;
  std::vector<permission::Rule> rules;
  for (const auto &[key, rule] : *info) {
    const std::string action = normalizeAction(key);
    if (const auto *effect = std::get_if<config_permission_v1::Action>(&rule)) {
      rules.push_back(permission::Rule{action, "*", *effect});
      continue;
    }
    for (const auto &[resource, effect] : std::get<config_permission_v1::Entries>(rule)) {
      rules.push_back(permission::Rule{action, resource, effect});
    }
  }
  if (rules.empty()) return std::nullopt;
  return rules;
}

std::string providerID(const std::string &input) {
  if (input == "azure-cognitive-services") return "azure";
  if (input == "google-vertex-anthropic") return "google-vertex";
  return input;
}

std::string packageSpecifier(const std::string &npm) {
  const std::string name = packageName(npm);
  if (name.starts_with(currentScope)) return name;
  return aisdk(npm);
}

std::optional<config::model::Selection> modelSelection(const std::optional<std::string> &input,
                                                       const std::optional<std::string> &variant) {
  if (!input) return std::nullopt;
  const auto decoded = decode<cfg::model::Selection>(Json(*input));
  if (!decoded.hasValue()) return std::nullopt;
  const cfg::model::Selection &selection = decoded.value();
  const std::optional<std::string> selected = selection.variant ? selection.variant : variant;
  cfg::model::Selection out;
  out.providerID = providerID(selection.providerID);
  out.model = selection.model;
  if (selected && !selected->empty() && selected->find('#') == std::string::npos) out.variant = selected;
  return out;
}

config::agent::Info migrateAgent(const config_agent_v1::Info &info) {
  cfg::agent::Info out;
  out.model = modelSelection(info.model, info.variant);
  std::map<std::string, Json> body = info.options ? *info.options : std::map<std::string, Json>{};
  if (info.temperature) body["temperature"] = *info.temperature;
  if (info.top_p) body["top_p"] = *info.top_p;
  if (!body.empty()) {
    cfg::provider::Request request;
    request.body = std::move(body);
    out.request = std::move(request);
  }
  out.system = info.prompt;
  out.description = info.description;
  out.mode = info.mode;
  out.hidden = info.hidden;
  if (info.color) out.color = info.color->starts_with('#') ? *info.color : "#aaaaaa";
  out.steps = info.steps;
  out.disabled = info.disable;
  out.permissions = permissions(info.permission);
  return out;
}

config::command::Info migrateCommand(const config_command_v1::Info &info) {
  cfg::command::Info out;
  out.template_ = info.template_;
  out.description = info.description;
  out.agent = info.agent;
  out.model = modelSelection(info.model, info.variant);
  out.subagent = info.subtask;
  return out;
}

mcp::TimeoutConfig migrateMcpTimeout(int64_t timeout) { return mcp::TimeoutConfig{timeout, timeout, timeout}; }

mcp::ServerConfig migrateMcp(const config_mcp_v1::Info &info) {
  if (const auto *local = std::get_if<config_mcp_v1::Local>(&info)) {
    mcp::LocalConfig out;
    out.command = local->command;
    out.cwd = local->cwd;
    out.environment = local->environment;
    if (local->enabled) out.disabled = !*local->enabled;
    out.codemode = local->codemode;
    if (local->timeout) out.timeout = migrateMcpTimeout(*local->timeout);
    out.protocol = local->protocol;
    return out;
  }
  const auto &remote = std::get<config_mcp_v1::Remote>(info);
  mcp::RemoteConfig out;
  out.url = remote.url;
  out.headers = remote.headers;
  if (remote.oauth) {
    if (const auto *flag = std::get_if<bool>(&*remote.oauth)) {
      out.oauth = mcp::OAuth(*flag);
    } else {
      const auto &oauth = std::get<config_mcp_v1::OAuth>(*remote.oauth);
      mcp::OAuthConfig migrated;
      migrated.client_id = oauth.clientId;
      migrated.client_secret = oauth.clientSecret;
      migrated.scope = oauth.scope;
      migrated.callback_port = oauth.callbackPort;
      migrated.redirect_uri = oauth.redirectUri;
      out.oauth = mcp::OAuth(migrated);
    }
  }
  if (remote.enabled) out.disabled = !*remote.enabled;
  out.codemode = remote.codemode;
  if (remote.timeout) out.timeout = migrateMcpTimeout(*remote.timeout);
  out.protocol = remote.protocol;
  return out;
}

config::provider::Info migrateProvider(const std::string &sourceID, const config_provider_v1::Info &info) {
  if (sourceID == "azure-cognitive-services") return migrateAzureCognitiveServicesProvider(info);
  if (sourceID == "google-vertex-anthropic") return migrateGoogleVertexAnthropicProvider(info);
  return migrateStandardProvider(info);
}

config::provider::ModelConfig migrateModel(const config_provider_v1::Model &info,
                                           const std::optional<std::string> &npm) {
  return migrateModelImpl(info, npm);
}

}  // namespace lazycode::schema::config_migrate_v1
