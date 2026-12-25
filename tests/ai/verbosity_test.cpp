#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/verbosity.hpp"
#include "schema/codec.hpp"
#include "schema/model.hpp"

namespace {

using lazycode::schema::Json;
using lazycode::schema::model::Info;
using lazycode::schema::model::Ref;
namespace verbosity = lazycode::ai::verbosity;

struct ModelEntry {
  Info model;
  std::optional<lazycode::schema::provider::Settings> providerSettings;
};

class FakeModels {
 public:
  Info add(const std::string &providerID,
           const Info &model,
           const std::optional<lazycode::schema::provider::Settings> &providerSettings = std::nullopt) {
    Info resolved = model;
    if (providerSettings && providerSettings->rest.contains("textVerbosity")) {
      if (!resolved.settings) resolved.settings = lazycode::schema::model::Settings{};
      resolved.settings->rest["textVerbosity"] = providerSettings->rest.at("textVerbosity");
    }
    entries_[{providerID, model.id}] = ModelEntry{resolved, providerSettings};
    return resolved;
  }

  const Info *get(const Ref &ref) const {
    auto it = entries_.find({ref.providerID, ref.id});
    if (it == entries_.end()) return nullptr;
    return &it->second.model;
  }

 private:
  std::map<std::pair<std::string, std::string>, ModelEntry> entries_;
};

Ref ref(const std::string &providerID, const std::string &id, const std::optional<std::string> &variant = std::nullopt) {
  Ref value;
  value.providerID = providerID;
  value.id = id;
  value.variant = variant;
  return value;
}

Info modelInfo(const std::string &providerID, const std::string &id) {
  return lazycode::schema::model::defaultInfo(providerID, id);
}

void addModel(FakeModels &models,
              const std::string &providerID,
              const std::string &packageName,
              const Info &model,
              const std::optional<lazycode::schema::provider::Settings> &providerSettings = std::nullopt) {
  Info value = model;
  value.package = packageName;
  models.add(providerID, value, providerSettings);
}

}  // namespace

TEST_CASE("sets known OpenAI Responses defaults without overriding configured or unknown models",
          "[verbosity]") {
  FakeModels models;

  {
    auto a = modelInfo("openai", "gpt-5.5");
    addModel(models, "openai", "@opencode/ai/providers/openai", a);
    auto b = modelInfo("openai", "gpt-5.6-luna-fast");
    addModel(models, "openai", "@opencode/ai/providers/openai", b);
    auto c = modelInfo("openai", "gpt-5.2-codex");
    addModel(models, "openai", "@opencode/ai/providers/openai", c);
    auto d = modelInfo("openai", "gpt-5-mini-fast");
    addModel(models, "openai", "@opencode/ai/providers/openai", d);
    auto e = modelInfo("openai", "gpt-6-astra-pro");
    addModel(models, "openai", "@opencode/ai/providers/openai", e);
    auto f = modelInfo("openai", "gpt-4o");
    addModel(models, "openai", "@opencode/ai/providers/openai", f);
    auto g = modelInfo("openai", "gpt-7");
    addModel(models, "openai", "@opencode/ai/providers/openai", g);
    auto h = modelInfo("openai", "gpt-5.7");
    addModel(models, "openai", "@opencode/ai/providers/openai", h);
    auto i = modelInfo("openai", "gpt-5.5-chat");
    addModel(models, "openai", "@opencode/ai/providers/openai", i);
    auto j = modelInfo("openai", "gpt-5.4-image-2");
    addModel(models, "openai", "@opencode/ai/providers/openai", j);
    auto k = modelInfo("openai", "gpt-6-astra");
    lazycode::schema::model::Variant quiet;
    quiet.id = "quiet";
    lazycode::schema::model::VariantSettings quietSettings;
    quietSettings.rest["textVerbosity"] = nullptr;
    quiet.settings = quietSettings;
    k.variants = {quiet};
    addModel(models, "openai", "@opencode/ai/providers/openai", k);
    auto l = modelInfo("openai", "chat");
    l.modelID = "gpt-5.5";
    addModel(models, "openai", "@opencode/ai/providers/openai/chat", l);
  }
  {
    auto alias = modelInfo("opencode", "astra-alias");
    alias.modelID = "gpt-6-astra";
    addModel(models, "opencode", "@opencode/ai/providers/openai/responses", alias);
    auto noDefault = modelInfo("opencode", "no-default");
    noDefault.modelID = "gpt-6-astra";
    lazycode::schema::model::Settings settings;
    settings.rest["textVerbosity"] = nullptr;
    noDefault.settings = settings;
    addModel(models, "opencode", "@opencode/ai/providers/openai/responses", noDefault);
  }
  {
    auto m = modelInfo("openrouter", "gpt-5.5");
    addModel(models, "openrouter", "@opencode/ai/providers/openrouter", m);
  }
  {
    lazycode::schema::provider::Settings providerSettings;
    providerSettings.rest["textVerbosity"] = "medium";
    auto m = modelInfo("configured", "gpt-5.5");
    addModel(models, "configured", "@opencode/ai/providers/openai", m, providerSettings);
  }
  {
    struct Extra {
      const char *providerID;
      const char *packageName;
      const char *modelID;
    };
    const Extra extras[] = {
        {"azure", "@opencode/ai/providers/azure/responses", "gpt-5.5"},
        {"bedrock-mantle", "@opencode/ai/providers/amazon-bedrock/mantle/responses", "openai.gpt-6-sol"},
        {"cloudflare", "@opencode/ai/providers/cloudflare-ai-gateway", "openai/gpt-5.6-sol"},
        {"vercel", "@opencode/ai/providers/vercel-ai-gateway", "openai/gpt-6-astra-fast"},
        {"azure-chat", "@opencode/ai/providers/azure/chat", "gpt-5.5"},
        {"bedrock-converse", "@opencode/ai/providers/amazon-bedrock", "global.openai.gpt-6-sol"},
        {"cloudflare-chat", "@opencode/ai/providers/cloudflare-ai-gateway", "workers-ai/gpt-5.5"},
        {"vercel-other", "@opencode/ai/providers/vercel-ai-gateway", "anthropic/gpt-5.5"},
    };
    for (const auto &extra : extras) {
      auto m = modelInfo(extra.providerID, "selected");
      m.modelID = extra.modelID;
      addModel(models, extra.providerID, extra.packageName, m);
    }
  }

  auto trigger = [&](const Ref &modelRef, Json options = Json::object()) {
    const auto *model = models.get(modelRef);
    if (model) verbosity::applyHook(*model, modelRef.variant, options);
    return options;
  };

  for (const char *kind : {"context", "compaction", "generate", "title"}) {
    (void)kind;
    const auto event = trigger(ref("openai", "gpt-5.5"));
    REQUIRE(event.at("textVerbosity").get<std::string>() == "low");
  }

  for (const char *id : {"gpt-5.6-luna-fast", "gpt-5.2-codex", "gpt-5-mini-fast", "gpt-6-astra-pro"}) {
    const auto event = trigger(ref("openai", id));
    REQUIRE(event.at("textVerbosity").get<std::string>() == "low");
  }

  const std::vector<Ref> unchanged = {
      ref("openai", "gpt-4o"),
      ref("openai", "gpt-7"),
      ref("openai", "gpt-5.7"),
      ref("openai", "gpt-5.5-chat"),
      ref("openai", "gpt-5.4-image-2"),
      ref("openai", "chat"),
      ref("openrouter", "gpt-5.5"),
      ref("configured", "gpt-5.5"),
      ref("azure-chat", "selected"),
      ref("bedrock-converse", "selected"),
      ref("cloudflare-chat", "selected"),
      ref("vercel-other", "selected"),
      ref("openai", "gpt-6-astra", "quiet"),
      ref("opencode", "no-default"),
  };
  for (const auto &model : unchanged) {
    const auto event = trigger(model);
    REQUIRE_FALSE(event.contains("textVerbosity"));
  }

  const auto alias = trigger(ref("opencode", "astra-alias"));
  REQUIRE(alias.at("textVerbosity").get<std::string>() == "low");

  for (const char *providerID : {"azure", "bedrock-mantle", "cloudflare", "vercel"}) {
    const auto event = trigger(ref(providerID, "selected"));
    REQUIRE(event.at("textVerbosity").get<std::string>() == "low");
  }

  const auto overridden = trigger(ref("openai", "gpt-5.5"), Json{{"textVerbosity", "high"}});
  REQUIRE(overridden.at("textVerbosity").get<std::string>() == "high");
}
