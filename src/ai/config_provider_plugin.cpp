#include "ai/config_provider_plugin.hpp"

#include <limits>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>

#include "ai/aisdk_native.hpp"
#include "ai/variant.hpp"
#include "schema/codec.hpp"
#include "schema/go_refusal.hpp"

namespace lazycode::ai::config_provider_plugin {
namespace {

namespace pe = ls::plugin_effect;
namespace ai_variant = ::lazycode::ai::variant;

using Json = ls::Json;

struct ModelInherit {
  std::optional<ls::model::Info> base;
};

template <class Out, class In>
std::optional<Out> mergeTyped(const std::optional<Out> &base, const std::optional<In> &overlay) {
  if (!base && !overlay) return std::nullopt;
  std::optional<Json> baseJson;
  std::optional<Json> overlayJson;
  if (base) baseJson = ls::encode(*base);
  if (overlay) overlayJson = ls::encode(*overlay);
  const auto merged = aisdk_native::mergeOverlay(baseJson, overlayJson);
  if (!merged) return std::nullopt;
  return ls::decodeSync<Out>(*merged);
}

std::optional<std::map<std::string, Json>> mergeJsonMap(
    const std::optional<std::map<std::string, Json>> &base,
    const std::optional<std::map<std::string, Json>> &overlay) {
  if (!base && !overlay) return std::nullopt;
  std::optional<Json> baseJson;
  std::optional<Json> overlayJson;
  if (base) baseJson = ls::encode(*base);
  if (overlay) overlayJson = ls::encode(*overlay);
  const auto merged = aisdk_native::mergeOverlay(baseJson, overlayJson);
  if (!merged) return std::nullopt;
  return ls::decodeSync<std::map<std::string, Json>>(*merged);
}

ls::model_compatibility::ProviderCompatibility mergeProviderCompatibility(
    const std::optional<ls::model_compatibility::ProviderCompatibility> &base,
    const ls::model_compatibility::ProviderCompatibility &overlay) {
  auto out = base.value_or(ls::model_compatibility::ProviderCompatibility{});
  if (overlay.reasoningField) out.reasoningField = overlay.reasoningField;
  if (overlay.requireReasoning) out.requireReasoning = overlay.requireReasoning;
  if (overlay.maxTokensField) out.maxTokensField = overlay.maxTokensField;
  if (overlay.requireFinishReason) out.requireFinishReason = overlay.requireFinishReason;
  if (overlay.requireAssistantAfterTool) out.requireAssistantAfterTool = overlay.requireAssistantAfterTool;
  if (overlay.supportsPromptCacheKey) out.supportsPromptCacheKey = overlay.supportsPromptCacheKey;
  if (overlay.streamUsage) out.streamUsage = overlay.streamUsage;
  if (overlay.cacheFormat) out.cacheFormat = overlay.cacheFormat;
  if (overlay.requireSignature) out.requireSignature = overlay.requireSignature;
  if (overlay.mediaInput) out.mediaInput = overlay.mediaInput;
  return out;
}

ls::model_compatibility::Compatibility mergeCompatibility(
    const std::optional<ls::model_compatibility::Compatibility> &base,
    const ls::model_compatibility::Compatibility &overlay) {
  auto out = base.value_or(ls::model_compatibility::Compatibility{});
  if (overlay.reasoningField) out.reasoningField = overlay.reasoningField;
  if (overlay.requireReasoning) out.requireReasoning = overlay.requireReasoning;
  if (overlay.maxTokensField) out.maxTokensField = overlay.maxTokensField;
  if (overlay.requireFinishReason) out.requireFinishReason = overlay.requireFinishReason;
  if (overlay.requireAssistantAfterTool) out.requireAssistantAfterTool = overlay.requireAssistantAfterTool;
  if (overlay.supportsPromptCacheKey) out.supportsPromptCacheKey = overlay.supportsPromptCacheKey;
  if (overlay.streamUsage) out.streamUsage = overlay.streamUsage;
  if (overlay.cacheFormat) out.cacheFormat = overlay.cacheFormat;
  if (overlay.requireSignature) out.requireSignature = overlay.requireSignature;
  if (overlay.supportsThinkingBlockBinding) out.supportsThinkingBlockBinding = overlay.supportsThinkingBlockBinding;
  if (overlay.supportsEffortUpdates) out.supportsEffortUpdates = overlay.supportsEffortUpdates;
  if (overlay.supportsSystemUpdates) out.supportsSystemUpdates = overlay.supportsSystemUpdates;
  if (overlay.mediaInput) out.mediaInput = overlay.mediaInput;
  return out;
}

ls::model::Capabilities mergeCapabilities(const ls::config::provider::Capabilities &config,
                                          const ls::model::Capabilities &base) {
  ls::model::Capabilities out;
  out.tools = config.tools.value_or(base.tools);
  out.freeform = config.freeform ? config.freeform : base.freeform;
  out.input = config.input ? *config.input : base.input;
  out.output = config.output ? *config.output : base.output;
  out.temperature = config.temperature ? config.temperature : base.temperature;
  return out;
}

void applyLimit(ls::model::Info::Limit &limit, const ls::config::provider::Limit &overlay) {
  if (overlay.context) limit.context = *overlay.context;
  if (overlay.input) limit.input = overlay.input;
  if (overlay.output) limit.output = *overlay.output;
}

bool providerHasBaseURL(const ls::config::provider::Info &item) {
  return item.settings && item.settings->rest.find("baseURL") != item.settings->rest.end();
}

std::optional<std::string> providerPackageOf(const pe::ProviderEditor &providers,
                                             const std::string &providerID) {
  if (!providers.get) return std::nullopt;
  const auto record = providers.get(providerID);
  if (!record || record->provider.package.empty()) return std::nullopt;
  return record->provider.package;
}

std::optional<std::string> providerPackageOf(const pe::ModelEditor &models,
                                             const std::string &providerID) {
  if (!models.provider.get) return std::nullopt;
  const auto record = models.provider.get(providerID);
  if (!record || record->provider.package.empty()) return std::nullopt;
  return record->provider.package;
}

ls::model::Info withPackage(const ls::model::Info &model,
                            const std::optional<std::string> &fallback) {
  ls::model::Info out = model;
  out.package = model.package ? model.package : fallback;
  return out;
}

double releaseMilliseconds(const std::string &value) {
  std::string normalized = value;
  if (normalized.size() == 7) normalized += "-01";
  if (const auto parsed = ls::go_refusal::parseDate(normalized)) {
    return static_cast<double>(*parsed);
  }
  return std::numeric_limits<double>::quiet_NaN();
}

std::optional<ls::model::Info> lookupBase(const std::optional<pe::ProviderRecord> &source,
                                          const ls::config::provider::ModelConfig &config,
                                          const std::string &alias) {
  if (!source) return std::nullopt;
  const std::string key = config.modelID ? *config.modelID : alias;
  auto found = source->models.find(key);
  if (found == source->models.end()) found = source->models.find(alias);
  if (found == source->models.end()) return std::nullopt;
  return found->second;
}

const ls::config::Info *documentInfo(const Entry &entry, bool includeIntegrationDocuments) {
  if (const auto *value = std::get_if<ls::config::Document>(&entry)) return &value->info;
  if (const auto *value = std::get_if<ls::config::integration::WellKnownDocument>(&entry)) return &value->info;
  if (includeIntegrationDocuments) {
    if (const auto *value = std::get_if<ls::config::integration::Document>(&entry)) return &value->info;
  }
  return nullptr;
}

std::optional<ls::config::model::Selection> latestModel(const Entries &entries) {
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    const auto *info = documentInfo(*it, true);
    if (info && info->model) return info->model;
  }
  return std::nullopt;
}

struct ProviderOverlayResult {
  std::optional<pe::ProviderRecord> current;
  std::optional<pe::ProviderRecord> source;
  bool changed = false;
};

ProviderOverlayResult overlayProvider(pe::ProviderEditor &providers, const std::string &providerID,
                                      const ls::config::provider::Info &item,
                                      const std::optional<std::string> &integrationID = std::nullopt) {
  const std::optional<pe::ProviderRecord> current =
      providers.get ? providers.get(providerID) : std::nullopt;
  std::optional<std::string> canonical;
  if (item.canonical) {
    canonical = item.canonical;
  } else if (current) {
    canonical = current->provider.canonical;
  }
  const std::string sourceKey = canonical ? *canonical : providerID;
  const std::optional<pe::ProviderRecord> source =
      providers.get ? providers.get(sourceKey) : std::nullopt;
  const std::optional<std::string> currentCanonical =
      current ? current->provider.canonical : std::nullopt;
  const bool changed = item.canonical.has_value() && !(item.canonical == currentCanonical);

  if (providers.update) {
    providers.update(providerID, [&](ls::provider::Info &provider) {
      if (changed && source && sourceKey != providerID) {
        const std::string id = provider.id;
        const std::optional<std::string> originalIntegrationID = provider.integrationID;
        provider = source->provider;
        provider.id = id;
        provider.integrationID = originalIntegrationID;
      }
      if (integrationID && !integrationID->empty()) provider.integrationID = *integrationID;
      provider.activation = ls::provider::Activation::enabled;
      if (item.canonical) provider.canonical = *item.canonical;
      if (item.name && !item.name->empty()) provider.name = *item.name;
      if (item.package) provider.package = *item.package;
      if (item.compatibility) {
        provider.compatibility = mergeProviderCompatibility(provider.compatibility, *item.compatibility);
      }
      if (item.settings) provider.settings = mergeTyped<ls::provider::Settings>(provider.settings, item.settings);
      if (item.headers) {
        provider.headers = aisdk_native::mergeHeaders(provider.headers, item.headers);
      }
      if (item.body) provider.body = mergeJsonMap(provider.body, item.body);
    });
  }
  return ProviderOverlayResult{current, source, changed};
}

template <class Editor>
void applyModelOverlay(Editor &models, const std::optional<std::string> &providerPackage,
                       const ls::config::provider::Info &item, const std::string &providerID,
                       const std::string &id, const ls::config::provider::ModelConfig &config,
                       const std::optional<ModelInherit> &inherit) {
  if (models.update) {
    models.update(providerID, id, [&](ls::model::Info &model) {
      if (inherit) {
        if (inherit->base) model = *inherit->base;
        if (item.package) model.package.reset();
        if (providerHasBaseURL(item) && model.settings &&
            model.settings->rest.find("baseURL") != model.settings->rest.end()) {
          model.settings->rest.erase("baseURL");
        }
      }
      if (config.type) model.type = *config.type;
      if (config.family) model.family = *config.family;
      if (config.name && !config.name->empty()) model.name = *config.name;
      if (config.modelID) model.modelID = *config.modelID;
      if (config.releaseDate) model.time.released = releaseMilliseconds(*config.releaseDate);
      if (config.compatibility) model.compatibility = mergeCompatibility(model.compatibility, *config.compatibility);
      if (config.package) model.package = *config.package;
      if (config.realtime) model.realtime = *config.realtime;
      if (config.settings) model.settings = mergeTyped<ls::model::Settings>(model.settings, config.settings);
      if (config.headers) model.headers = aisdk_native::mergeHeaders(model.headers, config.headers);
      if (config.body) model.body = mergeJsonMap(model.body, config.body);
      if (config.capabilities) model.capabilities = mergeCapabilities(*config.capabilities, model.capabilities);
      if (config.limit) applyLimit(model.limit, *config.limit);
    });
  }

  if (models.update) {
    models.update(providerID, id, [&](ls::model::Info &model) {
      if (config.capabilities && config.capabilities->reasoning) {
        const ls::model::Info source = withPackage(model, providerPackage);
        model.variants = ai_variant::resolve(source, ai_variant::supports(*config.capabilities->reasoning));
      }
      if (config.variants) {
        for (const auto &variantConfig : *config.variants) {
          ls::model::Variant *existing = nullptr;
          for (auto &variant : model.variants) {
            if (variant.id == variantConfig.id) {
              existing = &variant;
              break;
            }
          }
          if (!existing) {
            ls::model::Variant created;
            created.id = variantConfig.id;
            model.variants.push_back(std::move(created));
            existing = &model.variants.back();
          }
          if (variantConfig.settings) {
            existing->settings = mergeTyped<ls::model::VariantSettings, ls::config::provider::VariantSettings>(
                existing->settings, variantConfig.settings);
          }
          if (variantConfig.headers) {
            existing->headers = aisdk_native::mergeHeaders(existing->headers, variantConfig.headers);
          }
          if (variantConfig.body) existing->body = mergeJsonMap(existing->body, variantConfig.body);
        }
      }
      if (config.cost) {
        model.cost.clear();
        const auto append = [&](const ls::config::provider::Cost &cost) {
          ls::model::Cost out;
          if (cost.tier) out.tier = ls::model::CostTier{cost.tier->size};
          out.input = cost.input;
          out.output = cost.output;
          if (cost.cache) {
            if (cost.cache->read) out.cache.read = *cost.cache->read;
            if (cost.cache->write) out.cache.write = *cost.cache->write;
          }
          model.cost.push_back(std::move(out));
        };
        if (const auto *single = std::get_if<ls::config::provider::Cost>(&*config.cost)) {
          append(*single);
        } else {
          for (const auto &cost : std::get<std::vector<ls::config::provider::Cost>>(*config.cost)) append(cost);
        }
      }
      if (config.disabled) model.enabled = !*config.disabled;
    });
  }
}

}  // namespace

std::vector<std::pair<std::string, ls::config::provider::Info>> configuredProviders(
    const Entries &entries) {
  std::vector<std::pair<std::string, ls::config::provider::Info>> out;
  for (const Entry &entry : entries) {
    const auto *info = documentInfo(entry, false);
    if (!info || !info->providers) continue;
    for (const auto &[id, provider] : *info->providers) out.emplace_back(id, provider);
  }
  return out;
}

void applyIntegrations(const Entries &entries, pe::IntegrationEditor &integrations) {
  for (const auto &[id, provider] : configuredProviders(entries)) {
    const std::string integrationID = id;
    const bool hasIdentity = provider.identity && !provider.identity->empty();
    const auto current = integrations.get ? integrations.get(integrationID) : std::nullopt;
    if (hasIdentity && !current) continue;
    if (!current && integrations.method.update) {
      pe::IntegrationKeyMethodRegistration registration;
      registration.integrationID = integrationID;
      registration.method.label = "Manually enter API Key";
      integrations.method.update(registration);
    }
    if (integrations.update) {
      integrations.update(integrationID, [&](pe::IntegrationRef &integration) {
        if (provider.name && !provider.name->empty()) integration.name = *provider.name;
      });
    }
    if (provider.env && integrations.method.update) {
      pe::IntegrationEnvMethodRegistration registration;
      registration.integrationID = integrationID;
      registration.method.names = *provider.env;
      integrations.method.update(registration);
    }
  }
}

Sources applyProviders(const Entries &entries, pe::ProviderEditor &providers) {
  Sources sources;
  std::vector<ProviderSource> next;
  for (const auto &[providerID, item] : configuredProviders(entries)) {
    const ProviderOverlayResult overlay = overlayProvider(providers, providerID, item);
    if (item.identity && !item.identity->empty() && providers.update) {
      providers.update(providerID, [&](ls::provider::Info &provider) {
        if (!provider.experimental) provider.experimental = ls::provider::Info::Experimental{};
        provider.experimental->identity = *item.identity;
      });
    }

    std::map<std::string, ModelDefinition> definitions;
    if (item.models) {
      for (const auto &[alias, config] : *item.models) {
        const std::optional<ls::model::Info> base = lookupBase(overlay.source, config, alias);
        const bool inherit =
            overlay.changed || !overlay.current || overlay.current->models.find(alias) == overlay.current->models.end();
        definitions.emplace(alias, ModelDefinition{inherit, base});
        if (!inherit || !providers.models.update) continue;
        providers.models.update(providerID, alias, [&](ls::model::Info &model) {
          if (base) model = *base;
          if (item.package) model.package.reset();
        });
      }
    }

    if (providerHasBaseURL(item) && providers.get) {
      const auto current = providers.get(providerID);
      if (current) {
        for (const auto &[alias, model] : current->models) {
          if (!model.settings || model.settings->rest.find("baseURL") == model.settings->rest.end()) continue;
          if (!providers.models.update) continue;
          providers.models.update(providerID, alias, [](ls::model::Info &updated) {
            if (updated.settings) updated.settings->rest.erase("baseURL");
          });
        }
      }
    }

    next.push_back(ProviderSource{item, providerID, std::move(definitions)});
  }

  for (const auto &definition : next) {
    if (!definition.item.models || !providers.models.update) continue;
    for (const auto &[alias, config] : *definition.item.models) {
      if (!config.limit) continue;
      providers.models.update(definition.providerID, alias, [&](ls::model::Info &model) {
        applyLimit(model.limit, *config.limit);
      });
    }
  }

  sources.defaultModel = latestModel(entries);
  sources.models = std::move(next);
  return sources;
}

void applyModels(const Sources &sources, pe::ModelEditor &models) {
  if (sources.defaultModel && models.default_.set) {
    models.default_.set(sources.defaultModel->providerID, sources.defaultModel->model);
  }

  std::set<std::string> configured;
  for (const auto &definition : sources.models) {
    if (!definition.item.models) continue;
    const std::string &providerID = definition.providerID;
    for (const auto &[alias, config] : *definition.item.models) {
      std::optional<ModelDefinition> source;
      const auto found = definition.models.find(alias);
      if (found != definition.models.end()) source = found->second;

      const std::optional<ls::model::Info> existing =
          models.get ? models.get(providerID, alias) : std::nullopt;
      const bool hadVariants = existing && !existing->variants.empty();
      const std::string key = Json::array({providerID, alias}).dump();
      const bool inherit =
          !existing || (source && source->inherit && configured.find(key) != configured.end());
      configured.insert(key);

      std::optional<ModelInherit> inheritInput;
      if (inherit && source && source->base) inheritInput = ModelInherit{source->base};
      const std::optional<std::string> providerPackage = providerPackageOf(models, providerID);
      applyModelOverlay(models, providerPackage, definition.item, providerID, alias, config, inheritInput);

      bool repackaged = false;
      if (source && source->base && !source->base->variants.empty()) {
        const std::optional<ls::model::Info> updated =
            models.get ? models.get(providerID, alias) : std::nullopt;
        std::optional<std::string> currentPackage;
        if (updated) currentPackage = updated->package;
        repackaged = currentPackage != source->base->package;
      }

      const bool reasoningConfigured = config.capabilities && config.capabilities->reasoning.has_value();
      const bool noBaseAndNoVariants = !(source && source->base) && !hadVariants;
      if (!config.variants && !reasoningConfigured && (noBaseAndNoVariants || repackaged) && models.update) {
        models.update(providerID, alias, [&](ls::model::Info &model) {
          const ls::model::Info copy = withPackage(model, providerPackageOf(models, providerID));
          model.variants = ai_variant::resolve(copy);
        });
      }
    }
  }
}

void integrate(pe::ProviderEditor &providers, const ls::config::integration::Document &document) {
  if (!document.info.providers) return;
  for (const auto &[providerID, item] : *document.info.providers) {
    const ProviderOverlayResult overlay =
        overlayProvider(providers, providerID, item, document.integrationID);
    if (item.models) {
      for (const auto &[alias, config] : *item.models) {
        const auto source = overlay.source;
        const std::optional<ls::model::Info> base =
            source ? lookupBase(source, config, alias) : std::nullopt;
        const std::optional<std::string> providerPackage = providerPackageOf(providers, providerID);
        applyModelOverlay(providers.models, providerPackage, item, providerID, alias, config,
                          ModelInherit{base});
      }
    }
    const auto configured = providers.get ? providers.get(providerID) : std::nullopt;
    if (configured && providers.add) {
      pe::ProviderAddInput input;
      input.info = configured->provider;
      for (const auto &[id, model] : configured->models) {
        (void)id;
        input.models.push_back(model);
      }
      input.sourceConnection = document.connection;
      providers.add(input);
    }
  }
}

}  // namespace lazycode::ai::config_provider_plugin
