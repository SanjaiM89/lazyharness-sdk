#include "ai/provider_openai_context_caps.hpp"

#include <algorithm>
#include <limits>
#include <regex>

#include "ai/provider_claude_context_caps.hpp"

namespace lazycode::ai::provider_plugin::openai_context_caps {
namespace {

bool codexModelName(const std::string &id) {
  // /^gpt-\d+(?:\.\d+)?-(sol|terra)\b/
  static const std::regex pattern(R"(^gpt-\d+(?:\.\d+)?-(sol|terra)\b)");
  return std::regex_search(id, pattern);
}

bool gptListing(const schema::model::Info &model) {
  static const std::regex gpt(R"((^|[/.])gpt-)");
  const bool family = model.family.has_value() && std::regex_search(*model.family, std::regex(R"(^gpt(?:-|$))"));
  return family || std::regex_search(model.id, gpt) || std::regex_search(model.modelID, gpt);
}

}  // namespace

bool signedInMethod(std::string_view methodID) {
  return methodID == "chatgpt-browser" || methodID == "chatgpt-headless" ||
         methodID == "chatgpt-token-sharing";
}

std::optional<std::int64_t> standardInput(const schema::model::Info &model) {
  if (!gptListing(model)) return std::nullopt;
  const schema::model::Cost *base = nullptr;
  for (const auto &cost : model.cost) {
    if (!cost.tier) {
      base = &cost;
      break;
    }
  }
  if (!base) return std::nullopt;

  std::optional<std::int64_t> input;
  for (const auto &cost : model.cost) {
    if (!cost.tier || cost.tier->size <= 0) continue;
    if (cost.input <= base->input && cost.output <= base->output &&
        cost.cache.read <= base->cache.read && cost.cache.write <= base->cache.write) {
      continue;
    }
    if (!input || cost.tier->size < *input) input = cost.tier->size;
  }
  return input;
}

std::int64_t cap(const std::string &apiID) {
  static const std::regex pattern(R"(^gpt-(\d+)(?:\.(\d+))?)");
  std::smatch match;
  if (!std::regex_search(apiID, match, pattern)) return currentInput;
  if (apiID.find("-astra") != std::string::npos) return legacyInput;
  const std::int64_t major = std::stoll(match[1].str());
  const std::int64_t minor = match[2].matched ? std::stoll(match[2].str()) : 0;
  return (major > 6 || (major == 6 && minor >= 1)) ? currentInput : legacyInput;
}

void applyPlugin(Catalog &catalog, bool signedIn) {
  for (auto &[providerID, models] : catalog.providers) {
    const bool openai = providerID == "openai";
    for (auto &[modelID, model] : models) {
      (void)modelID;
      const std::string id = model.modelID.empty() ? model.id : model.modelID;
      // Codex also recommends 500k for newer Sol/Terra on direct API keys,
      // past the 272k price increase.
      const bool codex = openai && (signedIn || codexModelName(id));
      const std::optional<std::int64_t> input = codex ? std::optional<std::int64_t>(cap(id)) : standardInput(model);
      if (!input) continue;
      if (provider_plugin::claude_context_caps::inputWindow(model.limit) <= *input) continue;
      const std::int64_t output = model.limit.output;
      const std::int64_t context = model.limit.context != 0
                                       ? std::min(model.limit.context, *input + output)
                                       : *input + output;
      model.limit.input = *input;
      model.limit.context = context;
    }
  }
}

}  // namespace lazycode::ai::provider_plugin::openai_context_caps
