#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::schema::plugin_optimize {

struct ModelMatch {
  std::string id;
  std::optional<std::string> name;
  std::optional<std::string> family;

  bool operator==(const ModelMatch &) const = default;
};

enum class Mode { overridePrompt, append, afterFirstLine };

struct Rule {
  std::optional<std::string_view> (*optimize)(const ModelMatch &model);
  Mode mode;
};

extern const std::string_view PROMPT_GPT;
extern const std::string_view PROMPT_GPT_6_2;
extern const std::string_view PROMPT_ASTRA;
extern const std::string_view PROMPT_ASTRA_6_3;
extern const std::string_view PROMPT_META;
extern const std::string_view PROMPT_META_EMBER;
extern const std::string_view PROMPT_KIMI;
extern const std::string_view PROMPT_TRINITY;
extern const std::string_view PROMPT_ANTHROPIC;

std::optional<std::string_view> optimizeOpenAI(const ModelMatch &model);
std::optional<std::string_view> optimizeAnthropic(const ModelMatch &model);
std::optional<std::string_view> optimizeArcee(const ModelMatch &model);
std::optional<std::string_view> optimizeMetaEmber(const ModelMatch &model);
std::optional<std::string_view> optimizeMeta(const ModelMatch &model);
std::optional<std::string_view> optimizeKimi(const ModelMatch &model);

const std::vector<Rule> &openAIPluginRules();
const std::vector<Rule> &anthropicPluginRules();
const std::vector<Rule> &arceePluginRules();
const std::vector<Rule> &metaPluginRules();
const std::vector<Rule> &kimiPluginRules();
// Every rule in plugin registration order: OpenAI, Anthropic, Arcee, Meta, Kimi.
const std::vector<Rule> &allRules();

std::string combine(std::string_view text, std::string_view rendered, Mode mode);

// Applies rules in order, rendering each selected prompt template through
// SessionSystemPrompt.render with the event's tool names.
std::string applyRules(std::string_view base, const ModelMatch &model, const std::vector<std::string> &toolNames,
                       const std::vector<Rule> &rules);

// Pure single-source-of-truth prompt transform matching the registered plugins.
std::string apply(std::string_view base, const ModelMatch &model, const std::vector<std::string> &toolNames);

}  // namespace lazycode::schema::plugin_optimize
