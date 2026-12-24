#include "ai/providers/openai_options.hpp"

#include <algorithm>
#include <cctype>

namespace lazycode::ai::providers::openai_options {

namespace {

// The six native options the OpenAI providers read; unset keys are omitted.
lazycode::schema::Json openAINativeOptions(const lazycode::schema::Json &options) {
  lazycode::schema::Json out = lazycode::schema::Json::object();
  for (const char *key : {"store", "reasoningEffort", "reasoningSummary", "include", "textVerbosity", "serviceTier"}) {
    if (options.contains(key) && !options.at(key).is_null()) out[key] = options.at(key);
  }
  return out;
}

}  // namespace

std::optional<schema::NativeOptions> gpt5DefaultOptions(std::string modelID,
                                                        const std::optional<schema::Capabilities> &capabilities) {
  if (capabilities && capabilities->reasoning && capabilities->reasoning->supported == false) return std::nullopt;
  std::transform(modelID.begin(), modelID.end(), modelID.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (modelID.find("gpt-5") == std::string::npos) return std::nullopt;
  if (modelID.find("gpt-5-chat") != std::string::npos) return std::nullopt;
  if (modelID.find("gpt-5-pro") != std::string::npos) return std::nullopt;
  const auto result = openAINativeOptions({{"reasoningEffort", "medium"}, {"reasoningSummary", "auto"}});
  if (result.empty()) return std::nullopt;
  return std::optional<schema::NativeOptions>(result);
}

std::optional<schema::NativeOptions> openAIDefaultOptions(std::string modelID,
                                                          const std::optional<schema::Capabilities> &capabilities) {
  const auto store = openAINativeOptions({{"store", false}});
  return schema::mergeNativeOptions({store.empty() ? std::nullopt : std::optional<schema::NativeOptions>(store),
                                     gpt5DefaultOptions(std::move(modelID), capabilities)});
}

}  // namespace lazycode::ai::providers::openai_options
