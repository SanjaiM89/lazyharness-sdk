#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "ai/config_provider_plugin.hpp"
#include "ai/variant.hpp"
#include "schema/codec.hpp"
#include "schema/config.hpp"
#include "schema/config/integration.hpp"
#include "schema/config/model.hpp"
#include "schema/config/provider.hpp"
#include "schema/go_refusal.hpp"
#include "schema/model.hpp"
#include "schema/plugin_domains.hpp"
#include "schema/plugin_effect.hpp"
#include "schema/provider.hpp"

using namespace lazycode::schema;
namespace plugin = lazycode::ai::config_provider_plugin;
namespace pe = lazycode::schema::plugin_effect;

namespace {

using Entry = config::integration::Entry;

Json connectionJson() {
  return Json{{"type", "credential"}, {"id", "cred-1"}, {"label", "Credential"}, {"method", "key"}};
}

Entry directoryEntry(const std::string &path) {
  return decodeSync<config::Directory>(Json{{"type", "directory"}, {"path", path}});
}

Entry configDocument(const Json &info) {
  return decodeSync<config::Document>(Json{{"type", "document"}, {"info", info}});
}

Entry integrationDocument(const Json &info, const std::string &integrationID,
                          const Json &connection = connectionJson()) {
  return decodeSync<config::integration::Document>(Json{
      {"type", "document"}, {"info", info}, {"integrationID", integrationID}, {"connection", connection}});
}

Entry wellKnownDocument(const Json &info, const std::string &integrationID) {
  return decodeSync<config::integration::WellKnownDocument>(Json{
      {"type", "document"}, {"info", info}, {"integrationID", integrationID}});
}

struct ProviderHarness {
  std::map<std::string, pe::ProviderRecord> records;

  void ensureProvider(const std::string &id) {
    const auto [it, inserted] = records.try_emplace(id);
    if (inserted) it->second.provider = provider::empty(id);
  }

  std::optional<pe::ProviderRecord> getProvider(const std::string &id) const {
    const auto found = records.find(id);
    if (found == records.end()) return std::nullopt;
    return found->second;
  }

  std::vector<pe::ProviderRecord> listProviders() const {
    std::vector<pe::ProviderRecord> out;
    for (const auto &[id, record] : records) {
      (void)id;
      out.push_back(record);
    }
    return out;
  }

  void updateProvider(const std::string &id, const std::function<void(provider::Info &)> &callback) {
    ensureProvider(id);
    auto &record = records.at(id);
    callback(record.provider);
    record.provider.id = id;
  }

  void updateModel(const std::string &providerID, const std::string &modelID,
                   const std::function<void(model::Info &)> &callback) {
    ensureProvider(providerID);
    auto &models = records.at(providerID).models;
    auto found = models.find(modelID);
    model::Info model = found == models.end() ? model::defaultInfo(providerID, modelID) : found->second;
    callback(model);
    model.id = modelID;
    model.providerID = providerID;
    models[modelID] = std::move(model);
  }

  void addProvider(const pe::ProviderAddInput &input) {
    pe::ProviderRecord record;
    record.provider = input.info;
    for (const auto &item : input.models) {
      model::Info model = item;
      model.providerID = input.info.id;
      record.models[model.id] = std::move(model);
    }
    record.sourceConnection = input.sourceConnection;
    records[input.info.id] = std::move(record);
  }

  void setModels(const std::string &id, const std::vector<model::Info> &values) {
    ensureProvider(id);
    auto &models = records.at(id).models;
    models.clear();
    for (const auto &item : values) {
      model::Info model = item;
      model.providerID = id;
      models[model.id] = std::move(model);
    }
  }

  pe::ProviderEditor editor() {
    pe::ProviderEditor ed;
    ed.list = [this]() { return listProviders(); };
    ed.get = [this](const std::string &id) { return getProvider(id); };
    ed.add = [this](const pe::ProviderAddInput &input) { addProvider(input); };
    ed.update = [this](const std::string &id, std::function<void(provider::Info &)> callback) {
      updateProvider(id, callback);
    };
    ed.remove = [this](const std::string &id) { records.erase(id); };
    ed.models.set = [this](const std::string &id, const std::vector<model::Info> &models) {
      setModels(id, models);
    };
    ed.models.update = [this](const std::string &providerID, const std::string &modelID,
                              std::function<void(model::Info &)> callback) {
      updateModel(providerID, modelID, callback);
    };
    ed.models.remove = [this](const std::string &providerID, const std::string &modelID) {
      auto found = records.find(providerID);
      if (found == records.end()) return;
      found->second.models.erase(modelID);
    };
    return ed;
  }
};

struct ModelHarness {
  std::map<std::string, std::map<std::string, model::Info>> data;
  std::optional<model::Ref> defaultModel;
  const ProviderHarness *providers = nullptr;

  explicit ModelHarness(const ProviderHarness &providerHarness) : providers(&providerHarness) {
    for (const auto &[providerID, record] : providerHarness.records) data[providerID] = record.models;
  }

  std::optional<model::Info> getModel(const std::string &providerID, const std::string &modelID) const {
    const auto providerIt = data.find(providerID);
    if (providerIt == data.end()) return std::nullopt;
    const auto found = providerIt->second.find(modelID);
    if (found == providerIt->second.end()) return std::nullopt;
    return found->second;
  }

  void updateModel(const std::string &providerID, const std::string &modelID,
                   const std::function<void(model::Info &)> &callback) {
    const auto providerIt = data.find(providerID);
    if (providerIt == data.end()) return;
    auto &models = providerIt->second;
    const auto found = models.find(modelID);
    model::Info model = found == models.end() ? model::defaultInfo(providerID, modelID) : found->second;
    callback(model);
    model.id = modelID;
    model.providerID = providerID;
    models[modelID] = std::move(model);
  }

  pe::ModelEditor editor() {
    pe::ModelEditor ed;
    ed.list = [this](const std::optional<std::string> &providerID) {
      std::vector<model::Info> out;
      const auto append = [&](const std::map<std::string, model::Info> &models) {
        for (const auto &[id, model] : models) {
          (void)id;
          out.push_back(model);
        }
      };
      if (providerID) {
        const auto found = data.find(*providerID);
        if (found != data.end()) append(found->second);
      } else {
        for (const auto &[id, models] : data) {
          (void)id;
          append(models);
        }
      }
      return out;
    };
    ed.get = [this](const std::string &providerID, const std::string &modelID) {
      return getModel(providerID, modelID);
    };
    ed.update = [this](const std::string &providerID, const std::string &modelID,
                       std::function<void(model::Info &)> callback) {
      updateModel(providerID, modelID, callback);
    };
    ed.remove = [this](const std::string &providerID, const std::string &modelID) {
      auto found = data.find(providerID);
      if (found == data.end()) return;
      found->second.erase(modelID);
    };
    ed.default_.get = [this]() { return defaultModel; };
    ed.default_.set = [this](const std::string &providerID, const std::string &modelID) {
      defaultModel = model::Ref{modelID, providerID, std::nullopt};
    };
    ed.provider.list = [this]() { return providers->listProviders(); };
    ed.provider.get = [this](const std::string &providerID) {
      return providers->getProvider(providerID);
    };
    return ed;
  }
};

struct IntegrationHarness {
  struct State {
    pe::IntegrationRef ref;
    std::vector<pe::IntegrationMethod> methods;
  };
  std::map<std::string, State> integrations;

  State &ensure(const std::string &id) {
    const auto [it, inserted] = integrations.try_emplace(id);
    if (inserted) it->second.ref = pe::IntegrationRef{id, id};
    return it->second;
  }

  static void putMethod(std::vector<pe::IntegrationMethod> &methods,
                        const pe::IntegrationMethod &method) {
    for (auto &existing : methods) {
      if (existing.index() == method.index()) {
        existing = method;
        return;
      }
    }
    methods.push_back(method);
  }

  pe::IntegrationEditor editor() {
    pe::IntegrationEditor ed;
    ed.list = [this]() {
      std::vector<pe::IntegrationRef> out;
      for (const auto &[id, state] : integrations) {
        (void)id;
        out.push_back(state.ref);
      }
      return out;
    };
    ed.get = [this](const std::string &id) -> std::optional<pe::IntegrationRef> {
      const auto found = integrations.find(id);
      if (found == integrations.end()) return std::nullopt;
      return found->second.ref;
    };
    ed.update = [this](const std::string &id, std::function<void(pe::IntegrationRef &)> callback) {
      auto &state = ensure(id);
      callback(state.ref);
      state.ref.id = id;
    };
    ed.remove = [this](const std::string &id) { integrations.erase(id); };
    ed.method.update = [this](const pe::IntegrationMethodRegistration &registration) {
      std::visit(
          [&](const auto &value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, pe::IntegrationKeyMethodRegistration> ||
                          std::is_same_v<T, pe::IntegrationEnvMethodRegistration> ||
                          std::is_same_v<T, pe::IntegrationCommandMethodRegistration> ||
                          std::is_same_v<T, pe::IntegrationExternalMethodRegistration> ||
                          std::is_same_v<T, pe::IntegrationOAuthMethodRegistration>) {
              auto &state = ensure(value.integrationID);
              putMethod(state.methods, pe::IntegrationMethod{value.method});
            }
          },
          registration);
    };
    return ed;
  }
};

provider::Settings providerSettings(const Json &value) {
  return decodeSync<provider::Settings>(value);
}

model::Settings modelSettings(const Json &value) { return decodeSync<model::Settings>(value); }

model::Realtime realtime(const Json &value) { return decodeSync<model::Realtime>(value); }

model_compatibility::ProviderCompatibility providerCompatibility(const Json &value) {
  return decodeSync<model_compatibility::ProviderCompatibility>(value);
}

model_compatibility::Compatibility compatibility(const Json &value) {
  return decodeSync<model_compatibility::Compatibility>(value);
}

model::Variant variant(const std::string &id, std::optional<Json> body = std::nullopt) {
  model::Variant out;
  out.id = id;
  out.body = std::move(body);
  return out;
}

std::vector<std::string> variantIds(const std::vector<model::Variant> &variants) {
  std::vector<std::string> out;
  for (const auto &item : variants) out.push_back(item.id);
  return out;
}

}  // namespace

TEST_CASE("config provider plugin filters entries and selects latest default model",
          "[ai][config-provider-plugin]") {
  const std::vector<Entry> entries = {
      directoryEntry("/work"),
      configDocument(Json{{"providers", {{"first", Json{{"name", "First"}}}}}}),
      integrationDocument(Json{{"providers", {{"hidden", Json::object()}}}, {"model", "hidden/hidden"}},
                          "integration-a"),
      wellKnownDocument(Json{{"providers", {{"first", Json{{"name", "Well"}}},
                                           {"well", Json::object()}}},
                             {"model", "well/model#high"}},
                        "origin-a"),
      configDocument(Json{{"default_agent", "build"}}),
  };

  const auto configured = plugin::configuredProviders(entries);
  REQUIRE(configured.size() == 3);
  CHECK(configured[0].first == "first");
  CHECK(configured[0].second.name == "First");
  CHECK(configured[1].first == "first");
  CHECK(configured[1].second.name == "Well");
  CHECK(configured[2].first == "well");
  CHECK(configured[2].second.name == std::nullopt);

  ProviderHarness providers;
  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  CHECK_FALSE(providers.records.contains("hidden"));
  CHECK(providers.records.contains("first"));
  CHECK(providers.records.contains("well"));
  REQUIRE(sources.defaultModel.has_value());
  CHECK(*sources.defaultModel == config::model::Selection{"well", "model", "high"});
  REQUIRE(sources.models.size() == 3);
  CHECK(sources.models[0].providerID == "first");
  CHECK(sources.models[1].providerID == "first");
  CHECK(sources.models[2].providerID == "well");

  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);
  REQUIRE(models.defaultModel.has_value());
  CHECK(models.defaultModel->providerID == "well");
  CHECK(models.defaultModel->id == "model");
  CHECK_FALSE(models.defaultModel->variant.has_value());
}

TEST_CASE("provider overlay deep merges settings body headers and compatibility",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info base = provider::empty("custom");
  base.name = "Base";
  base.package = "old-package";
  base.compatibility = providerCompatibility(Json{{"reasoningField", "reasoning_content"},
                                                  {"requireReasoning", true},
                                                  {"maxTokensField", "max_tokens"},
                                                  {"cacheFormat", "anthropic"},
                                                  {"requireSignature", false}});
  base.settings = providerSettings(Json{{"timeout", 5},
                                        {"headerTimeout", false},
                                        {"compaction", {{"type", "summary"}}},
                                        {"nested", {{"a", 1}, {"b", 2}}},
                                        {"list", Json::array({1, 2})},
                                        {"baseURL", "https://old"}});
  base.headers = std::map<std::string, std::string>{{"Authorization", "a"}, {"X-Test", "old"}};
  base.body = std::map<std::string, Json>{
      {"nested", Json{{"x", 1}, {"y", 2}}}, {"keep", true}};
  providers.records["custom"] = pe::ProviderRecord{base, {}, std::nullopt};

  const Json customInfo = {
      {"name", "Configured"},
      {"package", "new-package"},
      {"compatibility",
       {{"requireReasoning", false},
        {"streamUsage", true},
        {"supportsPromptCacheKey", true}}},
      {"settings",
       {{"timeout", 10},
        {"transport", "websocket"},
        {"nested", {{"b", 3}, {"c", 4}}},
        {"list", Json::array({3})}}},
      {"headers", {{"authorization", "b"}, {"x-new", "n"}}},
      {"body", {{"nested", {{"y", 3}}}, {"add", Json::array({1})}}}};
  const std::vector<Entry> entries = {
      configDocument(Json{{"providers", {{"custom", customInfo}}}})};

  auto providerEditor = providers.editor();
  (void)plugin::applyProviders(entries, providerEditor);
  const auto &updated = providers.records.at("custom").provider;
  CHECK(updated.activation == provider::Activation::enabled);
  CHECK(updated.name == "Configured");
  CHECK(updated.package == "new-package");
  REQUIRE(updated.compatibility.has_value());
  CHECK(updated.compatibility->reasoningField == "reasoning_content");
  CHECK(updated.compatibility->requireReasoning == false);
  CHECK(updated.compatibility->maxTokensField == model_compatibility::MaxTokensField::max_tokens);
  CHECK(updated.compatibility->cacheFormat == model_compatibility::CacheFormat::anthropic);
  CHECK(updated.compatibility->requireSignature == false);
  CHECK(updated.compatibility->streamUsage == true);
  CHECK(updated.compatibility->supportsPromptCacheKey == true);
  REQUIRE(updated.settings.has_value());
  REQUIRE(updated.settings->timeout.has_value());
  CHECK(std::get<double>(*updated.settings->timeout) == 10);
  REQUIRE(updated.settings->headerTimeout.has_value());
  CHECK(std::get<bool>(*updated.settings->headerTimeout) == false);
  CHECK(updated.settings->compaction == provider::Compaction::summary);
  CHECK(updated.settings->transport == provider::Transport::websocket);
  CHECK(updated.settings->rest.at("nested") == Json({{"a", 1}, {"b", 3}, {"c", 4}}));
  CHECK(updated.settings->rest.at("list") == Json::array({3}));
  CHECK(updated.settings->rest.at("baseURL") == "https://old");
  REQUIRE(updated.headers.has_value());
  CHECK(*updated.headers ==
        std::map<std::string, std::string>{{"X-Test", "old"}, {"authorization", "b"}, {"x-new", "n"}});
  REQUIRE(updated.body.has_value());
  CHECK(updated.body->at("nested") == Json({{"x", 1}, {"y", 3}}));
  CHECK(updated.body->at("keep") == true);
  CHECK(updated.body->at("add") == Json::array({1}));

  const Json secondInfo = {{"providers", {{"custom", {{"name", ""}, {"package", ""}}}}}};
  const std::vector<Entry> second = {configDocument(secondInfo)};
  (void)plugin::applyProviders(second, providerEditor);
  const auto &updatedAgain = providers.records.at("custom").provider;
  CHECK(updatedAgain.name == "Configured");
  CHECK(updatedAgain.package.empty());
  CHECK(updatedAgain.activation == provider::Activation::enabled);
}

TEST_CASE("provider canonical copy preserves current identity and seeds source models",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info source = provider::empty("anthropic");
  source.name = "Anthropic";
  source.activation = provider::Activation::disabled;
  source.package = "source-package";
  source.integrationID = "source-integration";
  source.canonical = "source-canonical";
  source.compatibility = providerCompatibility(Json{{"streamUsage", true}});
  source.settings = providerSettings(Json{{"baseURL", "https://source"}});
  source.headers = std::map<std::string, std::string>{{"X-Source", "yes"}};
  source.body = std::map<std::string, Json>{{"body", true}};
  source.experimental = provider::Info::Experimental{.identity = "source-identity"};

  model::Info claude = model::defaultInfo("anthropic", "claude");
  claude.modelID = "claude-raw";
  claude.name = "Claude";
  claude.family = "claude";
  claude.package = "model-package";
  claude.settings = modelSettings(Json{{"baseURL", "https://model-source"}});
  claude.variants = {variant("high", Json{{"thinking", true}})};
  pe::ProviderRecord sourceRecord;
  sourceRecord.provider = source;
  sourceRecord.models["claude"] = claude;
  providers.records["anthropic"] = sourceRecord;

  const Json customModels = {
      {"claude", Json::object()},
      {"alias", {{"modelID", "claude"}}},
      {"absent", {{"modelID", "missing"}}}};
  const Json customInfo = {{"canonical", "anthropic"}, {"models", customModels}};
  const Json repackageInfo = {
      {"canonical", "anthropic"},
      {"package", "override-package"},
      {"models", {{"claude", Json::object()}}}};
  const std::vector<Entry> entries = {configDocument(Json{
      {"providers", {{"custom", customInfo}, {"repackage", repackageInfo}}}})};

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  REQUIRE(sources.models.size() == 2);

  const auto &custom = providers.records.at("custom");
  CHECK(custom.provider.id == "custom");
  CHECK(custom.provider.name == "Anthropic");
  CHECK(custom.provider.activation == provider::Activation::enabled);
  CHECK(custom.provider.package == "source-package");
  CHECK(custom.provider.canonical == "anthropic");
  CHECK_FALSE(custom.provider.integrationID.has_value());
  CHECK(custom.provider.compatibility == source.compatibility);
  CHECK(custom.provider.settings == source.settings);
  CHECK(custom.provider.headers == source.headers);
  CHECK(custom.provider.body == source.body);
  REQUIRE(custom.provider.experimental.has_value());
  CHECK(custom.provider.experimental->identity == "source-identity");

  REQUIRE(custom.models.contains("claude"));
  CHECK(custom.models.at("claude").id == "claude");
  CHECK(custom.models.at("claude").providerID == "custom");
  CHECK(custom.models.at("claude").modelID == "claude-raw");
  CHECK(custom.models.at("claude").name == "Claude");
  CHECK(custom.models.at("claude").family == "claude");
  CHECK(custom.models.at("claude").package == "model-package");
  CHECK(custom.models.at("claude").settings == claude.settings);
  CHECK(custom.models.at("claude").variants == claude.variants);

  REQUIRE(custom.models.contains("alias"));
  CHECK(custom.models.at("alias").id == "alias");
  CHECK(custom.models.at("alias").providerID == "custom");
  CHECK(custom.models.at("alias").modelID == "claude-raw");
  CHECK(custom.models.at("alias").package == "model-package");

  REQUIRE(custom.models.contains("absent"));
  CHECK(custom.models.at("absent").id == "absent");
  CHECK(custom.models.at("absent").name == "absent");
  CHECK_FALSE(custom.models.at("absent").package.has_value());
  CHECK(custom.models.at("absent").limit.context == 200000);
  CHECK(custom.models.at("absent").limit.output == 32000);

  const auto &repackaged = providers.records.at("repackage");
  CHECK(repackaged.provider.name == "Anthropic");
  CHECK(repackaged.provider.package == "override-package");
  CHECK(repackaged.provider.canonical == "anthropic");
  REQUIRE(repackaged.models.contains("claude"));
  CHECK(repackaged.models.at("claude").modelID == "claude-raw");
  CHECK_FALSE(repackaged.models.at("claude").package.has_value());
  CHECK(repackaged.models.at("claude").settings == claude.settings);
}

TEST_CASE("unchanged canonical provider keeps existing fields and seeds only new aliases",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info current = provider::empty("custom");
  current.name = "Custom";
  current.canonical = "anthropic";
  current.package = "current-package";
  provider::Info source = provider::empty("anthropic");
  source.name = "Anthropic";
  source.package = "source-package";

  model::Info existing = model::defaultInfo("custom", "existing");
  existing.name = "Existing";
  existing.package = "existing-package";
  existing.settings = modelSettings(Json{{"baseURL", "https://existing"}});
  providers.records["custom"] = pe::ProviderRecord{
      current, {{"existing", existing}}, std::nullopt};

  model::Info sourceExisting = model::defaultInfo("anthropic", "existing");
  sourceExisting.name = "Source Existing";
  sourceExisting.package = "source-existing-package";
  model::Info other = model::defaultInfo("anthropic", "other");
  other.name = "Other";
  other.package = "other-package";
  providers.records["anthropic"] = pe::ProviderRecord{
      source, {{"existing", sourceExisting}, {"other", other}}, std::nullopt};

  const Json existingModel = {{"name", "Renamed"}};
  const Json freshModel = {{"name", "Fresh"}};
  const Json otherModel = Json::object();
  const Json customInfo = {
      {"canonical", "anthropic"},
      {"models", {{"existing", existingModel}, {"fresh", freshModel}, {"other", otherModel}}}};
  const std::vector<Entry> entries = {configDocument(Json{
      {"providers", {{"custom", customInfo}}}})};

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  const auto &record = providers.records.at("custom");
  CHECK(record.provider.name == "Custom");
  CHECK(record.provider.package == "current-package");
  CHECK(record.provider.activation == provider::Activation::enabled);
  CHECK(record.provider.canonical == "anthropic");
  CHECK(record.models.at("existing").name == "Existing");
  CHECK(record.models.at("existing").package == "existing-package");
  CHECK(record.models.at("other").name == "Other");
  CHECK(record.models.at("other").package == "other-package");
  CHECK(record.models.at("fresh").name == "fresh");

  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);
  const auto existingAfter = models.getModel("custom", "existing");
  REQUIRE(existingAfter.has_value());
  CHECK(existingAfter->name == "Renamed");
  CHECK(existingAfter->package == "existing-package");
  const auto otherAfter = models.getModel("custom", "other");
  REQUIRE(otherAfter.has_value());
  CHECK(otherAfter->name == "Other");
  CHECK(otherAfter->package == "other-package");
  const auto freshAfter = models.getModel("custom", "fresh");
  REQUIRE(freshAfter.has_value());
  CHECK(freshAfter->name == "Fresh");
  CHECK_FALSE(freshAfter->package.has_value());
}

TEST_CASE("configured provider baseURL clears catalog model baseURLs and limits merge",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info gateway = provider::empty("gateway");
  gateway.package = "@opencode/ai/providers/openai/chat";
  model::Info chat = model::defaultInfo("gateway", "chat");
  chat.settings = modelSettings(Json{{"baseURL", "https://catalog"}, {"keep", "yes"}});
  chat.limit.context = 100000;
  chat.limit.input = 50000;
  chat.limit.output = 12000;
  model::Info pinned = model::defaultInfo("gateway", "pinned");
  pinned.limit.context = 90000;
  pinned.limit.input = 40000;
  model::Info other = model::defaultInfo("gateway", "other");
  other.settings = modelSettings(Json{{"baseURL", "https://other"}, {"other", true}});
  providers.records["gateway"] = pe::ProviderRecord{
      gateway,
      {{"chat", chat}, {"other", other}, {"pinned", pinned}},
      std::nullopt,
      };

  const Json gatewaySettings = {{"baseURL", "http://127.0.0.1:17322"}};
  const Json chatModel = {{"limit", {{"context", 32000}}}};
  const Json pinnedModel = {
      {"settings", {{"baseURL", "http://127.0.0.1:9000"}}},
      {"limit", {{"input", 1000}, {"output", 2000}}}};
  const Json gatewayInfo = {
      {"settings", gatewaySettings},
      {"models", {{"chat", chatModel}, {"pinned", pinnedModel}}}};
  const std::vector<Entry> entries = {configDocument(Json{
      {"providers", {{"gateway", gatewayInfo}}}})};

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  const auto &record = providers.records.at("gateway");
  REQUIRE(record.models.at("chat").settings.has_value());
  CHECK(record.models.at("chat").settings->rest.contains("keep"));
  CHECK_FALSE(record.models.at("chat").settings->rest.contains("baseURL"));
  CHECK(record.models.at("chat").limit.context == 32000);
  CHECK(record.models.at("chat").limit.input == 50000);
  CHECK(record.models.at("chat").limit.output == 12000);
  REQUIRE(record.models.at("other").settings.has_value());
  CHECK_FALSE(record.models.at("other").settings->rest.contains("baseURL"));
  CHECK(record.models.at("other").settings->rest.contains("other"));
  CHECK(record.models.at("pinned").limit.context == 90000);
  CHECK(record.models.at("pinned").limit.input == 1000);
  CHECK(record.models.at("pinned").limit.output == 2000);

  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);
  const auto chatAfter = models.getModel("gateway", "chat");
  const auto pinnedAfter = models.getModel("gateway", "pinned");
  REQUIRE(chatAfter.has_value());
  REQUIRE(pinnedAfter.has_value());
  REQUIRE(chatAfter->settings.has_value());
  CHECK_FALSE(chatAfter->settings->rest.contains("baseURL"));
  CHECK(chatAfter->settings->rest.at("keep") == "yes");
  CHECK(chatAfter->limit.context == 32000);
  CHECK(chatAfter->limit.input == 50000);
  CHECK(chatAfter->limit.output == 12000);
  REQUIRE(pinnedAfter->settings.has_value());
  CHECK(pinnedAfter->settings->rest.at("baseURL") == "http://127.0.0.1:9000");
  CHECK(pinnedAfter->limit.context == 90000);
  CHECK(pinnedAfter->limit.input == 1000);
  CHECK(pinnedAfter->limit.output == 2000);
}

TEST_CASE("provider identity updates experimental and integrations add key env methods",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  providers.records["named"] = pe::ProviderRecord{
      provider::empty("named"), {}, std::nullopt};
  providers.records["named"].provider.experimental =
      provider::Info::Experimental{.identity = "old-identity"};

  const std::vector<Entry> entries = {
      configDocument(Json{
          {"providers",
           {{"named", Json{{"identity", "work-identity"}, {"name", "Pretty Name"}}},
            {"plain",
             Json{{"name", "Plain Provider"},
                  {"env", Json::array({"PLAIN_KEY", "PLAIN_FALLBACK"})}}},
            {"empty-env", Json{{"env", Json::array()}}},
            {"blank-identity", Json{{"identity", ""}}},
            {"identity-only", Json{{"identity", "work-identity"}}}}}}),
  };

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  CHECK(sources.models.size() == 5);
  const auto &named = providers.records.at("named").provider;
  REQUIRE(named.experimental.has_value());
  CHECK(named.experimental->identity == "work-identity");
  CHECK(named.name == "Pretty Name");
  const auto &identityOnly = providers.records.at("identity-only").provider;
  REQUIRE(identityOnly.experimental.has_value());
  CHECK(identityOnly.experimental->identity == "work-identity");
  CHECK_FALSE(providers.records.at("blank-identity").provider.experimental.has_value());

  IntegrationHarness integrations;
  integrations.ensure("named").ref.name = "Existing Name";
  integrations.integrations.at("named").methods.push_back(
      pe::IntegrationKeyMethod{std::string("Existing Key"), std::nullopt});
  integrations.ensure("identity-only").ref.name = "Existing Identity Integration";
  auto integrationEditor = integrations.editor();
  plugin::applyIntegrations(entries, integrationEditor);

  CHECK(integrations.integrations.contains("identity-only"));
  CHECK(integrations.integrations.at("identity-only").ref.name == "Existing Identity Integration");

  const auto &namedIntegration = integrations.integrations.at("named");
  CHECK(namedIntegration.ref.name == "Pretty Name");
  REQUIRE(namedIntegration.methods.size() == 1);
  const auto *namedKey = std::get_if<pe::IntegrationKeyMethod>(&namedIntegration.methods[0]);
  REQUIRE(namedKey != nullptr);
  CHECK(namedKey->label == "Existing Key");

  const auto &plain = integrations.integrations.at("plain");
  CHECK(plain.ref.name == "Plain Provider");
  REQUIRE(plain.methods.size() == 2);
  const auto *plainKey = std::get_if<pe::IntegrationKeyMethod>(&plain.methods[0]);
  REQUIRE(plainKey != nullptr);
  CHECK(plainKey->label == "Manually enter API Key");
  const auto *plainEnv = std::get_if<pe::IntegrationEnvMethod>(&plain.methods[1]);
  REQUIRE(plainEnv != nullptr);
  CHECK(plainEnv->names == std::vector<std::string>{"PLAIN_KEY", "PLAIN_FALLBACK"});

  const auto &emptyEnv = integrations.integrations.at("empty-env");
  CHECK(emptyEnv.ref.name == "empty-env");
  REQUIRE(emptyEnv.methods.size() == 2);
  const auto *emptyEnvMethod = std::get_if<pe::IntegrationEnvMethod>(&emptyEnv.methods[1]);
  REQUIRE(emptyEnvMethod != nullptr);
  CHECK(emptyEnvMethod->names.empty());

  const auto &blankIdentity = integrations.integrations.at("blank-identity");
  REQUIRE(blankIdentity.methods.size() == 1);
  CHECK(std::holds_alternative<pe::IntegrationKeyMethod>(blankIdentity.methods[0]));
}

TEST_CASE("model overlay applies metadata capabilities realtime settings headers and limits",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info anchor = provider::empty("anchor");
  providers.records["anchor"] = pe::ProviderRecord{anchor, {}, std::nullopt};

  provider::Info current = provider::empty("p");
  current.package = "@opencode/ai/providers/anthropic";
  model::Info existing = model::defaultInfo("p", "m");
  existing.type = "chat";
  existing.family = "old-family";
  existing.name = "Old Name";
  existing.modelID = "old-model";
  existing.time.released = 1;
  existing.compatibility = compatibility(Json{{"reasoningField", "reasoning"},
                                               {"requireReasoning", true},
                                               {"streamUsage", false},
                                               {"supportsEffortUpdates", false}});
  existing.package = "old-package";
  existing.realtime = realtime(Json{{"protocol", "old"}, {"transports", Json::array({"webrtc"})}, {"auth", "none"}});
  existing.settings = modelSettings(Json{{"baseURL", "https://model-catalog"},
                                          {"nested", {{"a", 1}, {"b", 2}}},
                                          {"keep", true}});
  existing.headers = std::map<std::string, std::string>{{"X-Old", "old"}, {"X-Case", "old"}};
  existing.body = std::map<std::string, Json>{{"nested", Json{{"x", 1}, {"y", 2}}}, {"keep", true}};
  existing.capabilities = model::Capabilities{
      false,
      std::vector<tool::FreeformFormat>{tool::FreeformFormat::regex},
      {"text"},
      {"audio"},
      true};
  existing.limit = model::Info::Limit{100000, 50000, 10000};
  existing.status = "beta";
  existing.enabled = false;
  existing.cost = {model::Cost{std::nullopt, 1, 2, {3, 4}}};
  providers.records["p"] = pe::ProviderRecord{current, {{"m", existing}}, std::nullopt};

  const Json modelInfo = {
      {"type", "image"},
      {"family", "new-family"},
      {"name", ""},
      {"modelID", "external-model"},
      {"releaseDate", "2026-02"},
      {"compatibility",
       {{"requireReasoning", false},
        {"streamUsage", true},
        {"supportsThinkingBlockBinding", true},
        {"supportsEffortUpdates", true},
        {"supportsSystemUpdates", true}}},
      {"package", "new-package"},
      {"realtime", {{"protocol", "realtime"}, {"transports", Json::array({"websocket"})}}},
      {"settings",
       {{"compaction", {{"type", "native"}}},
        {"nested", {{"b", 3}, {"c", 4}}},
        {"headers", "value"}}},
      {"headers", {{"x-old", "new"}, {"x-new", "added"}}},
      {"body", {{"nested", {{"y", 3}}}, {"add", 7}}},
      {"capabilities",
       {{"tools", true},
        {"freeform", Json::array({"lark"})},
        {"input", Json::array({"text", "image"})},
        {"output", Json::array({"text"})},
        {"temperature", false}}},
      {"limit", {{"context", 123456}, {"output", 4321}}}};
  const std::vector<Entry> entries = {configDocument(Json{
      {"providers", {{"p", {{"models", {{"m", modelInfo}}}}}}}})};

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);

  const auto updated = models.getModel("p", "m");
  REQUIRE(updated.has_value());
  CHECK(updated->id == "m");
  CHECK(updated->providerID == "p");
  CHECK(updated->type == "image");
  CHECK(updated->family == "new-family");
  CHECK(updated->name == "Old Name");
  CHECK(updated->modelID == "external-model");
  CHECK(updated->time.released ==
        static_cast<double>(*go_refusal::parseDate("2026-02-01")));
  REQUIRE(updated->compatibility.has_value());
  CHECK(updated->compatibility->reasoningField == "reasoning");
  CHECK(updated->compatibility->requireReasoning == false);
  CHECK(updated->compatibility->streamUsage == true);
  CHECK(updated->compatibility->supportsThinkingBlockBinding == true);
  CHECK(updated->compatibility->supportsEffortUpdates == true);
  CHECK(updated->compatibility->supportsSystemUpdates == true);
  CHECK(updated->package == "new-package");
  REQUIRE(updated->realtime.has_value());
  CHECK(updated->realtime->protocol == "realtime");
  CHECK(updated->realtime->transports ==
        std::vector<model::RealtimeTransport>{model::RealtimeTransport::websocket});
  CHECK_FALSE(updated->realtime->auth.has_value());
  REQUIRE(updated->settings.has_value());
  CHECK(updated->settings->compaction == provider::Compaction::native);
  CHECK(updated->settings->rest.at("nested") == Json({{"a", 1}, {"b", 3}, {"c", 4}}));
  CHECK(updated->settings->rest.at("baseURL") == "https://model-catalog");
  CHECK(updated->settings->rest.at("keep") == true);
  CHECK(updated->settings->rest.at("headers") == "value");
  REQUIRE(updated->headers.has_value());
  CHECK(*updated->headers ==
        std::map<std::string, std::string>{{"X-Case", "old"}, {"x-new", "added"}, {"x-old", "new"}});
  REQUIRE(updated->body.has_value());
  CHECK(updated->body->at("nested") == Json({{"x", 1}, {"y", 3}}));
  CHECK(updated->body->at("keep") == true);
  CHECK(updated->body->at("add") == 7);
  CHECK(updated->capabilities.tools == true);
  CHECK(updated->capabilities.freeform ==
        std::optional<std::vector<tool::FreeformFormat>>{{tool::FreeformFormat::lark}});
  CHECK(updated->capabilities.input == std::vector<std::string>{"text", "image"});
  CHECK(updated->capabilities.output == std::vector<std::string>{"text"});
  CHECK(updated->capabilities.temperature == false);
  CHECK(updated->limit.context == 123456);
  CHECK(updated->limit.input == 50000);
  CHECK(updated->limit.output == 4321);
  CHECK(updated->status == "beta");
  CHECK(updated->enabled == false);
  CHECK(updated->cost == existing.cost);
}

TEST_CASE("model reasoning generates variants and config variants overlay them",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info current = provider::empty("p");
  current.package = "@opencode/ai/providers/anthropic";
  model::Info existing = model::defaultInfo("p", "claude");
  existing.package = "@opencode/ai/providers/anthropic";
  existing.variants = {
      variant("old", Json{{"legacy", true}}),
      variant("high", Json{{"nested", Json{{"a", 1}}}, {"keep", true}}),
  };
  existing.variants[1].settings = decodeSync<model::VariantSettings>(Json{{"rest", 1}});
  existing.variants[1].headers = std::map<std::string, std::string>{
      {"X-Variant", "old"}, {"X-Case", "old"}};
  providers.records["p"] = pe::ProviderRecord{current, {{"claude", existing}}, std::nullopt};

  const Json highVariant = {
      {"id", "high"},
      {"settings", {{"compaction", {{"type", "native"}}}, {"nested", {{"y", 2}}}}},
      {"headers", {{"x-variant", "new"}, {"x-added", "yes"}}},
      {"body", {{"nested", {{"b", 2}}}, {"add", 1}}}};
  const Json newVariant = {{"id", "new"}, {"headers", {{"X-New-Variant", "yes"}}}};
  const Json plainVariant = {{"id", "plain"}};
  const Json claudeModel = {
      {"capabilities",
       {{"reasoning",
         {{"supported", true}, {"effort", Json::array({"low", "high", "default"})}}}}},
      {"variants", Json::array({highVariant, newVariant, plainVariant})}};
  const std::vector<Entry> entries = {configDocument(Json{
      {"providers", {{"p", {{"models", {{"claude", claudeModel}}}}}}}})};

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);

  const auto updated = models.getModel("p", "claude");
  REQUIRE(updated.has_value());
  REQUIRE(updated->variants.size() == 4);
  CHECK(variantIds(updated->variants) ==
        std::vector<std::string>{"low", "high", "new", "plain"});
  const auto &low = updated->variants[0];
  REQUIRE(low.settings.has_value());
  CHECK(low.settings->rest.at("effort") == "low");
  CHECK(low.settings->rest.at("thinking") == Json{{"type", "adaptive"}, {"display", "summarized"}});
  const auto &high = updated->variants[1];
  REQUIRE(high.settings.has_value());
  CHECK(high.settings->compaction == provider::Compaction::native);
  CHECK(high.settings->rest.at("effort") == "high");
  CHECK(high.settings->rest.at("nested") == Json{{"y", 2}});
  REQUIRE(high.headers.has_value());
  CHECK(*high.headers == std::map<std::string, std::string>{
                             {"x-added", "yes"}, {"x-variant", "new"}});
  REQUIRE(high.body.has_value());
  CHECK(high.body->at("nested") == Json{{"b", 2}});
  CHECK(high.body->at("add") == 1);
  const auto &created = updated->variants[2];
  REQUIRE(created.headers.has_value());
  CHECK(created.headers->at("X-New-Variant") == "yes");
  CHECK_FALSE(created.settings.has_value());
  CHECK_FALSE(created.body.has_value());
  (void)modelSettings(Json::object());
}

TEST_CASE("model variants overlay without regeneration costs replace and disabled toggles",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info current = provider::empty("p");
  current.package = "@opencode/ai/providers/openai/chat";
  model::Info first = model::defaultInfo("p", "first");
  first.enabled = false;
  first.cost = {model::Cost{std::nullopt, 99, 99, {99, 99}}};
  first.variants = {
      variant("high", Json{{"nested", Json{{"a", 1}}}, {"keep", true}}),
      variant("old"),
  };
  first.variants[0].settings = decodeSync<model::VariantSettings>(Json{{"compaction", {{"type", "summary"}}}});
  first.variants[0].headers = std::map<std::string, std::string>{{"X-Base", "yes"}};
  model::Info second = model::defaultInfo("p", "second");
  second.enabled = true;
  providers.records["p"] = pe::ProviderRecord{current, {{"first", first}, {"second", second}}, std::nullopt};

  const Json highVariant = {
      {"id", "high"},
      {"settings", {{"encoding", "zstd"}, {"extra", true}}},
      {"headers", {{"x-base", "overridden"}, {"x-new", "added"}}},
      {"body", {{"nested", {{"b", 2}}}, {"add", 1}}}};
  const Json plainVariant = {{"id", "plain"}};
  const Json firstModel = {
      {"variants", Json::array({highVariant, plainVariant})},
      {"cost", {{"input", 1}, {"output", 2}}},
      {"disabled", false}};
  const Json secondCosts = Json::array({
      Json{{"tier", {{"type", "context"}, {"size", 200000}}},
           {"input", 3},
           {"output", 4},
           {"cache", {{"read", 1.5}}}},
      Json{{"input", 5}, {"output", 6}, {"cache", {{"write", 2.5}}}}});
  const Json secondModel = {{"cost", secondCosts}, {"disabled", true}};
  const std::vector<Entry> entries = {configDocument(Json{
      {"providers", {{"p", {{"models", {{"first", firstModel}, {"second", secondModel}}}}}}}})};

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);

  const auto firstAfter = models.getModel("p", "first");
  REQUIRE(firstAfter.has_value());
  CHECK(firstAfter->enabled == true);
  REQUIRE(firstAfter->variants.size() == 3);
  CHECK(variantIds(firstAfter->variants) == std::vector<std::string>{"high", "old", "plain"});
  const auto &high = firstAfter->variants[0];
  REQUIRE(high.settings.has_value());
  CHECK(high.settings->compaction == provider::Compaction::summary);
  CHECK(high.settings->encoding == provider::Encoding::zstd);
  CHECK(high.settings->rest.at("extra") == true);
  REQUIRE(high.headers.has_value());
  CHECK(*high.headers == std::map<std::string, std::string>{
                             {"x-base", "overridden"}, {"x-new", "added"}});
  REQUIRE(high.body.has_value());
  CHECK(high.body->at("nested") == Json{{"a", 1}, {"b", 2}});
  CHECK(high.body->at("keep") == true);
  CHECK(high.body->at("add") == 1);
  CHECK(firstAfter->variants[2].id == "plain");
  CHECK_FALSE(firstAfter->variants[2].settings.has_value());
  REQUIRE(firstAfter->cost.size() == 1);
  CHECK_FALSE(firstAfter->cost[0].tier.has_value());
  CHECK(firstAfter->cost[0].input == 1);
  CHECK(firstAfter->cost[0].output == 2);
  CHECK(firstAfter->cost[0].cache.read == 0);
  CHECK(firstAfter->cost[0].cache.write == 0);

  const auto secondAfter = models.getModel("p", "second");
  REQUIRE(secondAfter.has_value());
  CHECK(secondAfter->enabled == false);
  REQUIRE(secondAfter->cost.size() == 2);
  REQUIRE(secondAfter->cost[0].tier.has_value());
  CHECK(secondAfter->cost[0].tier->size == 200000);
  CHECK(secondAfter->cost[0].input == 3);
  CHECK(secondAfter->cost[0].output == 4);
  CHECK(secondAfter->cost[0].cache.read == 1.5);
  CHECK(secondAfter->cost[0].cache.write == 0);
  CHECK_FALSE(secondAfter->cost[1].tier.has_value());
  CHECK(secondAfter->cost[1].input == 5);
  CHECK(secondAfter->cost[1].output == 6);
  CHECK(secondAfter->cost[1].cache.read == 0);
  CHECK(secondAfter->cost[1].cache.write == 2.5);
}

TEST_CASE("model variant regeneration covers custom and repackaged models",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info provider = provider::empty("p");
  provider.package = "@opencode/ai/providers/amazon-bedrock";
  model::Info catalog = model::defaultInfo("p", "catalog");
  catalog.package = "@opencode/ai/providers/amazon-bedrock";
  catalog.variants = {variant("high", Json{{"additionalModelRequestFields", true}})};
  model::Info kept = model::defaultInfo("p", "kept");
  kept.variants = {variant("existing", Json{{"keep", true}})};
  model::Info noVariants = model::defaultInfo("p", "no-variants");
  noVariants.package = "@opencode/ai/providers/amazon-bedrock";
  providers.records["p"] = pe::ProviderRecord{
      provider,
      {{"catalog", catalog}, {"kept", kept}, {"no-variants", noVariants}},
      std::nullopt};

  const Json customModel = {{"modelID", "custom-raw"}};
  const Json keptModel = {{"name", "Kept Model"}};
  const Json catalogModel = {{"package", "@opencode/ai/providers/amazon-bedrock/mantle"}};
  const Json noVariantsModel = {{"package", "@opencode/ai/providers/amazon-bedrock/mantle"}};
  const std::vector<Entry> entries = {configDocument(Json{
      {"providers",
       {{"p",
         {{"models",
           {{"custom", customModel},
            {"kept", keptModel},
            {"catalog", catalogModel},
            {"no-variants", noVariantsModel}}}}}}}})};

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);

  const auto custom = models.getModel("p", "custom");
  REQUIRE(custom.has_value());
  CHECK(custom->modelID == "custom-raw");
  model::Info customExpected = *custom;
  customExpected.package = provider.package;
  customExpected.variants.clear();
  CHECK(variantIds(custom->variants) ==
        variantIds(lazycode::ai::variant::resolve(customExpected)));
  CHECK_FALSE(custom->variants.empty());

  const auto keptAfter = models.getModel("p", "kept");
  REQUIRE(keptAfter.has_value());
  CHECK(keptAfter->name == "Kept Model");
  CHECK(variantIds(keptAfter->variants) == std::vector<std::string>{"existing"});
  CHECK(keptAfter->variants[0].body == std::map<std::string, Json>{{"keep", true}});

  const auto catalogAfter = models.getModel("p", "catalog");
  REQUIRE(catalogAfter.has_value());
  model::Info catalogExpected = *catalogAfter;
  catalogExpected.variants.clear();
  CHECK(variantIds(catalogAfter->variants) ==
        variantIds(lazycode::ai::variant::resolve(catalogExpected)));
  CHECK(catalogAfter->variants != catalog.variants);

  const auto noVariantsAfter = models.getModel("p", "no-variants");
  REQUIRE(noVariantsAfter.has_value());
  CHECK(noVariantsAfter->variants.empty());
}

TEST_CASE("model aliases inherit base across documents and later config wins",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  provider::Info provider = provider::empty("p");
  model::Info base = model::defaultInfo("p", "base");
  base.modelID = "base-raw";
  base.name = "Base";
  base.package = "base-package";
  base.settings = modelSettings(Json{{"baseURL", "https://base"}, {"keep", true}});
  base.variants = {variant("base-variant")};
  providers.records["p"] = pe::ProviderRecord{provider, {{"base", base}}, std::nullopt};

  model::Info source = model::defaultInfo("p", "source-model");
  source.modelID = "source-raw";
  source.name = "Source";
  source.package = "source-package";
  source.settings = modelSettings(Json{{"baseURL", "https://source"}, {"keep", true}});
  providers.records["canonical"] = pe::ProviderRecord{
      provider::empty("canonical"), {{"base", source}, {"source-model", source}}, std::nullopt};

  const Json firstAlias = {{"modelID", "base"},
                           {"name", "First"},
                           {"limit", {{"context", 64000}}}};
  const Json secondAlias = {{"name", "Second"}, {"limit", {{"input", 2000}}}};
  const std::vector<Entry> entries = {
      configDocument(Json{{"providers", {{"p", {{"models", {{"alias", firstAlias}}}}}}}}),
      configDocument(Json{{"providers", {{"p", {{"models", {{"alias", secondAlias}}}}}}}}),
  };

  auto providerEditor = providers.editor();
  const plugin::Sources sources = plugin::applyProviders(entries, providerEditor);
  REQUIRE(sources.models.size() == 2);
  const auto &record = providers.records.at("p");
  REQUIRE(record.models.contains("alias"));
  CHECK(record.models.at("alias").name == "Base");
  CHECK(record.models.at("alias").modelID == "base-raw");
  CHECK(record.models.at("alias").package == "base-package");
  CHECK(record.models.at("alias").limit.context == 64000);
  CHECK(record.models.at("alias").limit.input == 2000);

  ModelHarness models(providers);
  auto modelEditor = models.editor();
  plugin::applyModels(sources, modelEditor);
  const auto aliasAfter = models.getModel("p", "alias");
  REQUIRE(aliasAfter.has_value());
  CHECK(aliasAfter->name == "Second");
  CHECK(aliasAfter->modelID == "base");
  CHECK(aliasAfter->package == "base-package");
  CHECK(aliasAfter->limit.context == 64000);
  CHECK(aliasAfter->limit.input == 2000);

  const Json resetAlias = {{"modelID", "source-model"}, {"name", "Reset"}};
  const Json canonicalInfo = {
      {"canonical", "canonical"},
      {"package", "provider-override"},
      {"settings", {{"baseURL", "https://provider"}}},
      {"models", {{"alias", resetAlias}}}};
  const std::vector<Entry> canonicalEntries = {
      configDocument(Json{{"providers", {{"p", canonicalInfo}}}})};
  ProviderHarness secondProviders;
  provider::Info secondProvider = provider::empty("p");
  model::Info oldModel = model::defaultInfo("p", "alias");
  oldModel.name = "Old";
  oldModel.package = "old-package";
  oldModel.settings = modelSettings(Json{{"baseURL", "https://old"}, {"keep", true}});
  secondProviders.records["p"] = pe::ProviderRecord{secondProvider, {{"alias", oldModel}}, std::nullopt};
  secondProviders.records["canonical"] = pe::ProviderRecord{
      provider::empty("canonical"), {{"source-model", source}}, std::nullopt};

  auto secondEditor = secondProviders.editor();
  const plugin::Sources secondSources = plugin::applyProviders(canonicalEntries, secondEditor);
  ModelHarness secondModels(secondProviders);
  auto secondModelEditor = secondModels.editor();
  plugin::applyModels(secondSources, secondModelEditor);
  const auto reset = secondModels.getModel("p", "alias");
  REQUIRE(reset.has_value());
  CHECK(reset->name == "Reset");
  CHECK(reset->modelID == "source-model");
  CHECK(reset->package == std::nullopt);
  REQUIRE(reset->settings.has_value());
  CHECK_FALSE(reset->settings->rest.contains("baseURL"));
  CHECK(reset->settings->rest.contains("keep"));
}

TEST_CASE("integrate applies integration providers and binds source connection",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  ProviderHarness catalog;
  provider::Info anthropic = provider::empty("anthropic");
  anthropic.name = "Anthropic";
  anthropic.package = "@opencode/ai/providers/anthropic";
  anthropic.integrationID = "catalog-integration";
  model::Info claude = model::defaultInfo("anthropic", "claude");
  claude.modelID = "claude-raw";
  claude.name = "Claude";
  claude.package = "@opencode/ai/providers/anthropic";
  claude.settings = modelSettings(Json{{"baseURL", "https://catalog"}, {"keep", true}});
  claude.variants = {variant("high")};
  providers.records["anthropic"] = pe::ProviderRecord{
      anthropic, {{"claude", claude}}, std::nullopt};

  model::Info existing = model::defaultInfo("custom", "alias");
  existing.name = "Old Alias";
  existing.package = "old-package";
  existing.settings = modelSettings(Json{{"baseURL", "https://old"}, {"keep", true}});
  providers.records["custom"] = pe::ProviderRecord{
      provider::empty("custom"), {{"alias", existing}}, std::nullopt};

  const Json aliasConfig = {{"modelID", "missing"},
                           {"name", "Configured Alias"},
                           {"limit", {{"context", 1234}}}};
  const Json freshConfig = {{"modelID", "claude"}, {"name", "Fresh"}};
  const Json customProviderConfig = {
      {"canonical", "anthropic"},
      {"name", "Console Custom"},
      {"package", ""},
      {"settings", {{"baseURL", "https://provider"}}},
      {"models", {{"alias", aliasConfig}, {"fresh", freshConfig}}}};
  const Json documentJson = {
      {"type", "document"},
      {"integrationID", "console-account"},
      {"connection", connectionJson()},
      {"info", {{"providers", {{"custom", customProviderConfig}}}}}};
  const auto document = decodeSync<config::integration::Document>(documentJson);

  auto providerEditor = providers.editor();
  plugin::integrate(providerEditor, document);

  const auto &record = providers.records.at("custom");
  CHECK(record.provider.id == "custom");
  CHECK(record.provider.name == "Console Custom");
  CHECK(record.provider.integrationID == "console-account");
  CHECK(record.provider.activation == provider::Activation::enabled);
  CHECK(record.provider.canonical == "anthropic");
  CHECK(record.provider.package.empty());
  CHECK(record.sourceConnection == document.connection);

  REQUIRE(record.models.contains("alias"));
  CHECK(record.models.at("alias").name == "Configured Alias");
  CHECK(record.models.at("alias").package == std::nullopt);
  CHECK(record.models.at("alias").limit.context == 1234);
  REQUIRE(record.models.at("alias").settings.has_value());
  CHECK_FALSE(record.models.at("alias").settings->rest.contains("baseURL"));
  CHECK(record.models.at("alias").settings->rest.contains("keep"));

  REQUIRE(record.models.contains("fresh"));
  CHECK(record.models.at("fresh").id == "fresh");
  CHECK(record.models.at("fresh").providerID == "custom");
  CHECK(record.models.at("fresh").modelID == "claude");
  CHECK(record.models.at("fresh").package == std::nullopt);
  CHECK(record.models.at("fresh").name == "Fresh");
  CHECK(record.models.at("fresh").variants.size() == 1);
  REQUIRE(record.models.at("fresh").settings.has_value());
  CHECK_FALSE(record.models.at("fresh").settings->rest.contains("baseURL"));
  CHECK(record.models.at("fresh").settings->rest.contains("keep"));
  (void)catalog;
}

TEST_CASE("integrate creates a missing provider with integration binding and a model alias",
          "[ai][config-provider-plugin]") {
  ProviderHarness providers;
  const Json remoteConfig = {{"models", {{"chat", {{"name", "Chat"}}}}}};
  const Json documentJson = {
      {"type", "document"},
      {"integrationID", "console"},
      {"connection", Json{{"type", "env"}, {"name", "CONSOLE_API_KEY"}}},
      {"info", {{"providers", {{"remote", remoteConfig}}}}}};
  const auto document = decodeSync<config::integration::Document>(documentJson);

  auto providerEditor = providers.editor();
  plugin::integrate(providerEditor, document);
  const auto &record = providers.records.at("remote");
  CHECK(record.provider.id == "remote");
  CHECK(record.provider.name == "remote");
  CHECK(record.provider.integrationID == "console");
  CHECK(record.provider.activation == provider::Activation::enabled);
  CHECK(record.provider.package.empty());
  REQUIRE(record.sourceConnection.has_value());
  CHECK(*record.sourceConnection == document.connection);
  REQUIRE(record.models.contains("chat"));
  CHECK(record.models.at("chat").id == "chat");
  CHECK(record.models.at("chat").providerID == "remote");
  CHECK(record.models.at("chat").name == "Chat");
  CHECK(record.models.at("chat").modelID == "chat");
  CHECK(record.models.at("chat").limit.context == 200000);
}
