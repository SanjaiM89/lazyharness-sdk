#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config.hpp"
#include "schema/local_providers.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::local_providers;

namespace {

config::Entry providerDocument(const std::string &id, const Json &settings) {
  Json provider = Json::object();
  provider["settings"] = settings;
  Json providers = Json::object();
  providers[id] = provider;
  Json info = Json::object();
  info["providers"] = providers;
  return decodeValue<config::Document>(Json{{"type", "document"}, {"info", info}});
}

Json loadedInstances(std::initializer_list<int64_t> lengths) {
  Json out = Json::array();
  for (const int64_t length : lengths) out.push_back(Json{{"config", {{"context_length", length}}}});
  return out;
}

Json lmStudioModel(const std::string &type, const std::string &key, const std::string &display,
                   const Json &loaded, const Json &maxContext) {
  return Json{{"type", type},
              {"key", key},
              {"display_name", display},
              {"loaded_instances", loaded},
              {"max_context_length", maxContext}};
}

Json vllmModel(const std::string &id, const std::string &ownedBy, const Json &maxModelLen) {
  return Json{{"id", id},         {"object", "model"}, {"created", 1},
              {"owned_by", ownedBy}, {"root", id},     {"parent", nullptr},
              {"max_model_len", maxModelLen}, {"permission", Json::array()}};
}

Json ollamaDetails(const std::string &family) {
  return Json{{"format", "gguf"},
              {"family", family},
              {"families", Json::array({family})},
              {"parameter_size", "8B"},
              {"quantization_level", "Q4_K_M"}};
}

Json ollamaSummary(const std::string &model, const std::string &digest, const std::string &family = "llama") {
  return Json{{"name", model},
              {"model", model},
              {"modified_at", "2026-01-01T00:00:00Z"},
              {"size", 1000000},
              {"digest", digest},
              {"details", ollamaDetails(family)}};
}

Json ollamaShowJson(const std::string &family, std::initializer_list<const char *> capabilities, int64_t context) {
  Json caps = Json::array();
  for (const char *capability : capabilities) caps.push_back(capability);
  Json info = Json::object();
  info["general.architecture"] = family;
  info[family + ".context_length"] = context;
  Json details = Json::object();
  details["parent_model"] = "";
  details["format"] = "gguf";
  details["family"] = family;
  details["families"] = Json::array({family});
  details["parameter_size"] = "8B";
  details["quantization_level"] = "Q4_K_M";
  return Json{{"parameters", "temperature 0.7"},
              {"details", details},
              {"capabilities", caps},
              {"model_info", info}};
}

}  // namespace

TEST_CASE("local provider configured source resolves baseURL, apiKey and suffix-stripped endpoint",
          "[local-providers]") {
  const std::vector<config::Entry> empty;
  const std::string origin = "http://127.0.0.1:1234";

  const ResolvedSource defaults = configured(empty, "lmstudio", origin, "/(?:api/)?v1$");
  CHECK(defaults.baseURL == "http://127.0.0.1:1234/v1");
  CHECK_FALSE(defaults.apiKey.has_value());
  CHECK_FALSE(defaults.explicit_);
  CHECK(defaults.root == std::optional<std::string>{"http://127.0.0.1:1234"});
  CHECK(defaults.hasEndpoint());
  CHECK(defaults.endpoint("/api/v1/models") == std::optional<std::string>{"http://127.0.0.1:1234/api/v1/models"});
  CHECK(defaults.endpoint("") == defaults.root);

  const std::vector<config::Entry> configuredProxy = {
      providerDocument("lmstudio", Json{{"baseURL", "http://127.0.0.1:4321/proxy/v1"}, {"apiKey", "secret"}})};
  const ResolvedSource proxy = configured(configuredProxy, "lmstudio", origin, "/(?:api/)?v1$");
  CHECK(proxy.baseURL == "http://127.0.0.1:4321/proxy/v1");
  CHECK(proxy.apiKey == std::optional<std::string>{"secret"});
  CHECK(proxy.explicit_);
  CHECK(proxy.root == std::optional<std::string>{"http://127.0.0.1:4321/proxy"});
  CHECK(proxy.endpoint("/api/v1/models") ==
        std::optional<std::string>{"http://127.0.0.1:4321/proxy/api/v1/models"});

  const std::vector<config::Entry> apiBase = {
      providerDocument("lmstudio", Json{{"baseURL", "http://127.0.0.1:4321/proxy/api/v1"}, {"apiKey", "api-secret"}})};
  const ResolvedSource api = configured(apiBase, "lmstudio", origin, "/(?:api/)?v1$");
  CHECK(api.baseURL == "http://127.0.0.1:4321/proxy/api/v1");
  CHECK(api.root == std::optional<std::string>{"http://127.0.0.1:4321/proxy"});
  CHECK(api.endpoint("/api/v1/models") ==
        std::optional<std::string>{"http://127.0.0.1:4321/proxy/api/v1/models"});

  const ResolvedSource trailing = configured(empty, "lmstudio", std::string("http://host///"), "/v1$");
  CHECK(trailing.baseURL == "http://host/v1");
  CHECK(trailing.root == std::optional<std::string>{"http://host"});
  const std::vector<config::Entry> trailingBase = {
      providerDocument("lmstudio", Json{{"baseURL", "http://host/proxy/v1///"}})};
  const ResolvedSource trimmed = configured(trailingBase, "lmstudio", std::nullopt, "/v1$");
  CHECK(trimmed.baseURL == "http://host/proxy/v1");
  CHECK(trimmed.root == std::optional<std::string>{"http://host/proxy"});

  const std::vector<config::Entry> nullKey = {
      providerDocument("lmstudio", Json{{"baseURL", "http://127.0.0.1:4321/proxy/v1"}, {"apiKey", "secret"}}),
      providerDocument("lmstudio", Json{{"apiKey", nullptr}})};
  const ResolvedSource cleared = configured(nullKey, "lmstudio", origin, "/v1$");
  CHECK(cleared.baseURL == "http://127.0.0.1:4321/proxy/v1");
  CHECK_FALSE(cleared.apiKey.has_value());
  CHECK(cleared.explicit_);

  const std::vector<config::Entry> emptyKey = {providerDocument("lmstudio", Json{{"apiKey", ""}})};
  CHECK(configured(emptyKey, "lmstudio", origin, "/v1$").apiKey == std::optional<std::string>{""});

  const std::string vllmOrigin = "http://127.0.0.1:8000";
  const ResolvedSource vllmDefaults = configured(empty, "vllm", vllmOrigin);
  CHECK(vllmDefaults.baseURL == "http://127.0.0.1:8000/v1");
  CHECK(vllmDefaults.root == std::optional<std::string>{"http://127.0.0.1:8000"});
  CHECK(vllmDefaults.endpoint("/v1/models") == std::optional<std::string>{"http://127.0.0.1:8000/v1/models"});
  const std::vector<config::Entry> vllmConfigured = {
      providerDocument("vllm", Json{{"baseURL", "http://127.0.0.1:4321/proxy/v1"}, {"apiKey", "secret"}})};
  const ResolvedSource vllmProxy = configured(vllmConfigured, "vllm", vllmOrigin);
  CHECK(vllmProxy.root == std::optional<std::string>{"http://127.0.0.1:4321/proxy"});
  CHECK(vllmProxy.endpoint("/health") == std::optional<std::string>{"http://127.0.0.1:4321/proxy/health"});
  CHECK(vllmProxy.endpoint("/v1/models") ==
        std::optional<std::string>{"http://127.0.0.1:4321/proxy/v1/models"});

  const ResolvedSource ollamaDefaults = configured(empty, "ollama", std::string("http://127.0.0.1:11434"),
                                                  "/(?:v1|api)$");
  CHECK(ollamaDefaults.root == std::optional<std::string>{"http://127.0.0.1:11434"});
  CHECK(ollamaDefaults.endpoint("/api/tags") == std::optional<std::string>{"http://127.0.0.1:11434/api/tags"});
  const std::vector<config::Entry> ollamaV1 = {
      providerDocument("ollama", Json{{"baseURL", "http://127.0.0.1:4321/proxy/v1"}})};
  const std::vector<config::Entry> ollamaApi = {
      providerDocument("ollama", Json{{"baseURL", "http://127.0.0.1:4321/proxy/api"}})};
  for (const auto &entries : {ollamaV1, ollamaApi}) {
    const ResolvedSource resolved = configured(entries, "ollama", std::string("http://127.0.0.1:11434"),
                                               "/(?:v1|api)$");
    CHECK(resolved.root == std::optional<std::string>{"http://127.0.0.1:4321/proxy"});
    CHECK(resolved.endpoint("/api/tags") == std::optional<std::string>{"http://127.0.0.1:4321/proxy/api/tags"});
  }

  const std::vector<config::Entry> invalid = {
      providerDocument("vllm", Json{{"baseURL", "not a url"}, {"apiKey", "key"}})};
  const ResolvedSource bad = configured(invalid, "vllm", std::nullopt);
  CHECK(bad.baseURL == "not a url");
  CHECK(bad.apiKey == std::optional<std::string>{"key"});
  CHECK(bad.explicit_);
  CHECK_FALSE(bad.root.has_value());
  CHECK_FALSE(bad.hasEndpoint());
  CHECK_FALSE(bad.endpoint("/health").has_value());

  const std::vector<config::Entry> nonHttp = {
      providerDocument("vllm", Json{{"baseURL", "ftp://host/v1"}})};
  CHECK_FALSE(configured(nonHttp, "vllm", std::nullopt).root.has_value());

  const std::vector<config::Entry> emptyBase = {providerDocument("vllm", Json{{"baseURL", ""}})};
  const ResolvedSource emptyUrl = configured(emptyBase, "vllm", std::nullopt);
  CHECK(emptyUrl.baseURL.empty());
  CHECK(emptyUrl.explicit_);
  CHECK_FALSE(emptyUrl.root.has_value());

  const std::vector<config::Entry> wrongTypes =
      {providerDocument("vllm", Json{{"baseURL", 5}, {"apiKey", 7}})};
  const ResolvedSource fallback = configured(wrongTypes, "vllm", vllmOrigin);
  CHECK(fallback.baseURL == "http://127.0.0.1:8000/v1");
  CHECK_FALSE(fallback.apiKey.has_value());
  CHECK_FALSE(fallback.explicit_);
  CHECK(fallback.root == std::optional<std::string>{"http://127.0.0.1:8000"});
}

TEST_CASE("LM Studio discovery filters and sorts models and maps capabilities and context", "[local-providers]") {
  Json gemma = lmStudioModel("llm", "google/gemma-4-26b-a4b", "Gemma 4 26B A4B",
                             loadedInstances({32768, 16384}), 262144);
  gemma["architecture"] = "gemma4";
  gemma["capabilities"] = Json{{"vision", true}, {"trained_for_tool_use", true}};

  Json deepseek =
      lmStudioModel("llm", "deepseek-r1", "DeepSeek R1", loadedInstances({}), 131072);
  deepseek["architecture"] = "deepseek";
  deepseek["capabilities"] = Json{{"vision", false}, {"trained_for_tool_use", false}};

  const Json unknown = lmStudioModel("llm", "unknown-context", "Unknown Context", loadedInstances({}), 0);
  const Json embedding = lmStudioModel("embedding", "nomic-embed", "Nomic Embed", loadedInstances({}), 2048);
  Json decision = lmStudioModel("decision", "clef-flash", "Clef Flash", loadedInstances({}), nullptr);
  decision["has_vision_adapter"] = true;
  const Json noKey = lmStudioModel("llm", "", "No Key", loadedInstances({}), 1);
  const Json fallback = lmStudioModel("llm", "fallback", "", loadedInstances({}), nullptr);

  const Json response = Json{{"models", Json::array({gemma, deepseek, unknown, embedding, decision, noKey, fallback})}};
  const std::vector<LmStudioRemoteModel> models = parseLmStudioModels(response);
  REQUIRE(models.size() == 5);
  CHECK(models[0].key == "clef-flash");
  CHECK(models[1].key == "deepseek-r1");
  CHECK(models[2].key == "fallback");
  CHECK(models[3].key == "google/gemma-4-26b-a4b");
  CHECK(models[4].key == "unknown-context");

  CHECK(models[0].type == "decision");
  CHECK_FALSE(models[0].max_context_length.has_value());
  CHECK(models[0].has_vision_adapter == std::optional<bool>{true});
  CHECK_FALSE(models[0].capabilities_vision.has_value());
  CHECK(models[3].architecture == std::optional<std::string>{"gemma4"});
  CHECK(models[3].loaded_context_lengths == std::vector<int64_t>{32768, 16384});
  CHECK(models[3].capabilities_vision == std::optional<bool>{true});
  CHECK(models[3].capabilities_trained_for_tool_use == std::optional<bool>{true});

  const LocalModel gemmaModel = lmStudioModel(models[3]);
  CHECK(gemmaModel.id == "google/gemma-4-26b-a4b");
  CHECK(gemmaModel.name == std::optional<std::string>{"Gemma 4 26B A4B"});
  CHECK(gemmaModel.family == std::optional<std::string>{"gemma4"});
  CHECK(gemmaModel.type == std::optional<std::string>{"chat"});
  CHECK(gemmaModel.tools == std::optional<bool>{true});
  CHECK(gemmaModel.vision == std::optional<bool>{true});
  CHECK(gemmaModel.context == std::optional<int64_t>{16384});

  const LocalModel deepseekModel = lmStudioModel(models[1]);
  CHECK(deepseekModel.family == std::optional<std::string>{"deepseek"});
  CHECK(deepseekModel.tools == std::optional<bool>{false});
  CHECK(deepseekModel.vision == std::optional<bool>{false});
  CHECK(deepseekModel.context == std::optional<int64_t>{131072});

  const LocalModel fallbackModel = lmStudioModel(models[2]);
  CHECK(fallbackModel.name == std::optional<std::string>{"fallback"});
  CHECK_FALSE(fallbackModel.tools.has_value());
  CHECK_FALSE(fallbackModel.vision.has_value());
  CHECK_FALSE(fallbackModel.context.has_value());

  const LocalModel unknownModel = lmStudioModel(models[4]);
  CHECK(unknownModel.name == std::optional<std::string>{"Unknown Context"});
  CHECK_FALSE(unknownModel.family.has_value());
  CHECK(unknownModel.context == std::optional<int64_t>{0});

  const LocalModel decisionModel = lmStudioModel(models[0]);
  CHECK(decisionModel.type == std::optional<std::string>{"decision"});
  CHECK(decisionModel.vision == std::optional<bool>{true});
  CHECK(decisionModel.tools == std::optional<bool>{});
  CHECK_FALSE(decisionModel.tools.has_value());
  CHECK_FALSE(decisionModel.context.has_value());

  CHECK_THROWS_AS(parseLmStudioModels(Json::object()), DecodeFailure);
  CHECK_THROWS_AS(parseLmStudioModels(Json{{"models", "nope"}}), DecodeFailure);

  Json badLoaded = fallback;
  badLoaded["loaded_instances"] = Json::array({Json{{"config", Json::object()}}});
  CHECK_THROWS_AS(parseLmStudioModels(Json{{"models", Json::array({badLoaded})}}), DecodeFailure);
  Json badCapabilities = fallback;
  badCapabilities["capabilities"] = Json{{"vision", true}};
  CHECK_THROWS_AS(parseLmStudioModels(Json{{"models", Json::array({badCapabilities})}}), DecodeFailure);
  Json wrongCapabilities = fallback;
  wrongCapabilities["capabilities"] = nullptr;
  CHECK_THROWS_AS(parseLmStudioModels(Json{{"models", Json::array({wrongCapabilities})}}), DecodeFailure);
}

TEST_CASE("vLLM discovery filters owned models and maps configured context", "[local-providers]") {
  const Json response = Json{
      {"object", "list"},
      {"data", Json::array({vllmModel("Qwen/Qwen3-Coder", "vllm", 65536),
                            vllmModel("unknown-limit", "vllm", 0),
                            vllmModel("foreign-model", "other", 4096),
                            vllmModel("", "vllm", 1),
                            vllmModel("null-context", "vllm", nullptr)})}};

  const std::vector<VllmRemoteModel> models = parseVllmModels(response);
  REQUIRE(models.size() == 3);
  CHECK(models[0].id == "Qwen/Qwen3-Coder");
  CHECK(models[1].id == "null-context");
  CHECK(models[2].id == "unknown-limit");

  const LocalModel coder = vllmModel(models[0]);
  CHECK(coder.id == "Qwen/Qwen3-Coder");
  CHECK_FALSE(coder.name.has_value());
  CHECK_FALSE(coder.family.has_value());
  CHECK_FALSE(coder.tools.has_value());
  CHECK_FALSE(coder.vision.has_value());
  CHECK(coder.context == std::optional<int64_t>{65536});
  CHECK_FALSE(coder.type.has_value());

  const LocalModel nullContext = vllmModel(models[1]);
  CHECK_FALSE(nullContext.context.has_value());
  CHECK(vllmModel(models[2]).context == std::optional<int64_t>{0});

  CHECK_THROWS_AS(parseVllmModels(Json::object()), DecodeFailure);
  CHECK_THROWS_AS(parseVllmModels(Json{{"data", Json::object()}}), DecodeFailure);
  CHECK_THROWS_AS(parseVllmModels(Json{{"data", Json::array({Json{{"id", "x"}}})}}), DecodeFailure);
}

TEST_CASE("Ollama discovery parses tags and show metadata and maps model fields", "[local-providers]") {
  const Json tags = Json{
      {"models", Json::array({ollamaSummary("gemma3:4b", "gemma-digest", "gemma3"),
                              ollamaSummary("unknown-context", "unknown-digest"),
                              ollamaSummary("nomic-embed", "embed-digest"),
                              ollamaSummary("removed-model", "removed-digest"),
                              ollamaSummary("", "empty-digest")})}};
  const std::vector<OllamaSummary> summaries = parseOllamaTags(tags);
  REQUIRE(summaries.size() == 4);
  CHECK(summaries[0].model == "gemma3:4b");
  CHECK(summaries[1].model == "nomic-embed");
  CHECK(summaries[2].model == "removed-model");
  CHECK(summaries[3].model == "unknown-context");
  CHECK(summaries[0].name == "gemma3:4b");
  CHECK(summaries[0].modified_at == "2026-01-01T00:00:00Z");
  CHECK(summaries[0].size == 1000000);
  CHECK(summaries[0].digest == "gemma-digest");
  CHECK(summaries[0].details.format == "gguf");
  CHECK(summaries[0].details.family == "gemma3");
  CHECK(summaries[0].details.families ==
        std::optional<std::vector<std::string>>{std::vector<std::string>{"gemma3"}});
  CHECK(summaries[0].details.parameter_size == "8B");
  CHECK(summaries[0].details.quantization_level == "Q4_K_M");
  CHECK_FALSE(summaries[0].details.parent_model.has_value());
  CHECK_FALSE(summaries[0].remote_model.has_value());
  CHECK_FALSE(summaries[0].remote_host.has_value());

  const OllamaShow gemmaShow =
      parseOllamaShow(ollamaShowJson("gemma3", {"completion", "tools", "vision"}, 131072));
  CHECK(gemmaShow.parameters == std::optional<std::string>{"temperature 0.7"});
  REQUIRE(gemmaShow.details.has_value());
  CHECK(gemmaShow.details->family == "gemma3");
  CHECK(gemmaShow.details->parent_model == std::optional<std::string>{""});
  CHECK(gemmaShow.capabilities ==
        std::optional<std::vector<std::string>>{std::vector<std::string>{"completion", "tools", "vision"}});
  REQUIRE(gemmaShow.model_info.has_value());
  CHECK(gemmaShow.model_info->at("gemma3.context_length") == 131072);

  const LocalModel gemma = ollamaModel(OllamaDiscovered{summaries[0], gemmaShow});
  CHECK(gemma.id == "gemma3:4b");
  CHECK(gemma.name == std::optional<std::string>{"gemma3:4b"});
  CHECK(gemma.family == std::optional<std::string>{"gemma3"});
  CHECK(gemma.tools == std::optional<bool>{true});
  CHECK(gemma.vision == std::optional<bool>{true});
  CHECK(gemma.context == std::optional<int64_t>{131072});
  CHECK_FALSE(gemma.type.has_value());

  const OllamaShow nomicShow = parseOllamaShow(ollamaShowJson("nomic-bert", {"embedding"}, 8192));
  LocalModel nomic = ollamaModel(OllamaDiscovered{summaries[1], nomicShow});
  // The summary's family is "llama"; show details override it.
  CHECK(nomic.family == std::optional<std::string>{"nomic-bert"});
  CHECK(nomic.tools == std::optional<bool>{false});
  CHECK(nomic.vision == std::optional<bool>{false});
  CHECK(nomic.context == std::optional<int64_t>{8192});

  const OllamaShow unknownShow = parseOllamaShow(ollamaShowJson("unknown", {"completion"}, 0));
  const LocalModel unknown = ollamaModel(OllamaDiscovered{summaries[3], unknownShow});
  CHECK(unknown.family == std::optional<std::string>{"unknown"});
  CHECK(unknown.tools == std::optional<bool>{false});
  CHECK(unknown.vision == std::optional<bool>{false});
  CHECK_FALSE(unknown.context.has_value());

  const OllamaShow emptyShow = parseOllamaShow(Json::object());
  CHECK_FALSE(emptyShow.parameters.has_value());
  CHECK_FALSE(emptyShow.license.has_value());
  CHECK_FALSE(emptyShow.modified_at.has_value());
  CHECK_FALSE(emptyShow.details.has_value());
  CHECK_FALSE(emptyShow.template_.has_value());
  CHECK_FALSE(emptyShow.capabilities.has_value());
  CHECK_FALSE(emptyShow.model_info.has_value());
  OllamaSummary unnamed = summaries[0];
  unnamed.name.clear();
  const LocalModel fallbackName = ollamaModel(OllamaDiscovered{unnamed, emptyShow});
  CHECK(fallbackName.name == std::optional<std::string>{"gemma3:4b"});
  CHECK(fallbackName.family == std::optional<std::string>{"gemma3"});
  CHECK_FALSE(fallbackName.tools.has_value());
  CHECK_FALSE(fallbackName.vision.has_value());
  CHECK_FALSE(fallbackName.context.has_value());

  Json blankFamilyDetails = ollamaDetails("");
  blankFamilyDetails["parent_model"] = "";
  OllamaShow blankFamilyShow;
  blankFamilyShow.details = parseOllamaShow(Json{{"details", blankFamilyDetails}}).details;
  CHECK(ollamaModel(OllamaDiscovered{summaries[0], blankFamilyShow}).family ==
        std::optional<std::string>{"gemma3"});

  Json multipleContext = Json::object();
  multipleContext["a.context_length"] = 0;
  multipleContext["b.context_length"] = 4096;
  multipleContext["c.context_length"] = 8192;
  OllamaShow multipleShow;
  multipleShow.model_info = multipleContext;
  CHECK(ollamaModel(OllamaDiscovered{summaries[0], multipleShow}).context == std::optional<int64_t>{4096});

  Json noSuffixContext = Json::object();
  noSuffixContext["context_length"] = 100;
  OllamaShow noSuffixShow;
  noSuffixShow.model_info = noSuffixContext;
  CHECK_FALSE(ollamaModel(OllamaDiscovered{summaries[0], noSuffixShow}).context.has_value());

  CHECK(ollamaShowBody("gemma3:4b") == Json{{"model", "gemma3:4b"}});

  CHECK_THROWS_AS(parseOllamaTags(Json::object()), DecodeFailure);
  CHECK_THROWS_AS(parseOllamaTags(Json{{"models", Json::array({Json{{"name", "x"}}})}}), DecodeFailure);
  Json badSize = ollamaSummary("m", "d");
  badSize["size"] = "large";
  CHECK_THROWS_AS(parseOllamaTags(Json{{"models", Json::array({badSize})}}), DecodeFailure);
  CHECK_THROWS_AS(parseOllamaShow(Json{{"capabilities", "nope"}}), DecodeFailure);
  CHECK_THROWS_AS(parseOllamaShow(Json{{"capabilities", Json::array({1})}}), DecodeFailure);
  CHECK_THROWS_AS(parseOllamaShow(Json{{"details", Json::object()}}), DecodeFailure);
  CHECK_THROWS_AS(parseOllamaShow(Json{{"model_info", Json::array()}}), DecodeFailure);
  CHECK_THROWS_AS(parseOllamaShow(Json{{"parameters", nullptr}}), DecodeFailure);
}
