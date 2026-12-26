#include "ai/variant.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ai/aisdk_native.hpp"
#include "ai/provider_package_metadata.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::variant {
namespace {

namespace mdl = schema::model;
namespace cfg_provider = schema::config::provider;
using schema::Json;

constexpr int64_t ANTHROPIC_OUTPUT_TOKEN_MAX = 32'000;
// Alibaba thinking budget variants stay under 64k instead of reaching the
// model's whole output limit.
constexpr int64_t ALIBABA_THINKING_BUDGET_MAX = 64'000;

struct Overlay {
  std::optional<Json> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<Json> body;
};

Overlay settingsOverlay(Json value) {
  Overlay out;
  out.settings = std::move(value);
  return out;
}

Overlay bodyOverlay(Json value) {
  Overlay out;
  out.body = std::move(value);
  return out;
}

// Object spread at the overlay's top level: right replaces each property.
Overlay spread(const Overlay &left, const Overlay &right) {
  Overlay out = left;
  if (right.settings) out.settings = right.settings;
  if (right.headers) out.headers = right.headers;
  if (right.body) out.body = right.body;
  return out;
}

// Object spread at the JSON object's top level: right replaces each key.
Json mergeJson(const Json &base, const Json &overlay) {
  if (!base.is_object() || !overlay.is_object()) return overlay;
  Json out = base;
  for (auto it = overlay.begin(); it != overlay.end(); ++it) out[it.key()] = it.value();
  return out;
}

mdl::Variant makeVariant(const std::string &id, const Overlay &overlay) {
  mdl::Variant out;
  out.id = id;
  if (overlay.settings) out.settings = schema::decodeValue<mdl::VariantSettings>(*overlay.settings);
  if (overlay.headers) out.headers = overlay.headers;
  if (overlay.body) out.body = schema::decodeValue<std::map<std::string, Json>>(*overlay.body);
  return out;
}

std::string lowerAscii(const std::string &value) {
  std::string out = value;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return out;
}

const std::vector<std::string> &defaultEfforts() {
  static const std::vector<std::string> value = {"low", "medium", "high"};
  return value;
}

std::vector<std::string> valuesOr(const Support &support, const std::vector<std::string> &fallback) {
  if (support.values) return *support.values;
  return fallback;
}

template <class Spell>
std::vector<mdl::Variant> efforts(const std::vector<std::string> &values, Spell spell) {
  std::vector<mdl::Variant> out;
  out.reserve(values.size());
  for (const auto &effort : values) out.push_back(makeVariant(effort, spell(effort)));
  return out;
}

std::vector<mdl::Variant> toggle(const Overlay &off, const Overlay &on) {
  return {makeVariant("none", off), makeVariant("thinking", on)};
}

Json adaptiveThinking() {
  return Json{{"type", "adaptive"}, {"display", "summarized"}};
}

Overlay thinking(const std::string &type, Json extra = Json::object()) {
  Json inner = Json::object();
  inner["type"] = type;
  for (auto it = extra.begin(); it != extra.end(); ++it) inner[it.key()] = it.value();
  return settingsOverlay(Json{{"thinking", inner}});
}

Overlay thinkingBudget(int64_t tokens) {
  return thinking("enabled", Json{{"budgetTokens", tokens}});
}

Overlay thinkingBody(const std::string &type) {
  return bodyOverlay(Json{{"thinking", Json{{"type", type}}}});
}

Overlay reasoningEffort(const std::string &effort) {
  return settingsOverlay(Json{{"reasoningEffort", effort}});
}

Overlay reasoningEnabled(bool enabled) {
  return settingsOverlay(Json{{"reasoning", Json{{"enabled", enabled}}}});
}

Overlay enableThinking(bool enabled) {
  return settingsOverlay(Json{{"enableThinking", enabled}});
}

Overlay chatTemplate(Json kwargs) {
  return bodyOverlay(Json{{"chat_template_kwargs", std::move(kwargs)}});
}

std::vector<mdl::Variant> templateToggle(const std::string &key) {
  Json off = Json::object();
  off[key] = false;
  Json on = Json::object();
  on[key] = true;
  return toggle(chatTemplate(std::move(off)), chatTemplate(std::move(on)));
}

template <class Spell>
std::vector<mdl::Variant> budgets(const mdl::Info &model, const Support &support, Spell spell,
                                  std::optional<int64_t> ceiling = std::nullopt) {
  const int64_t effective = ceiling.value_or(model.limit.output);
  const int64_t maximum =
      std::min({support.max.value_or(effective - 1), model.limit.output - 1, effective - 1});
  if (maximum <= 0) return {};
  const int64_t high =
      std::min(std::max(support.min.value_or(0), (maximum + 1) / 2), maximum);
  return {makeVariant("high", spell(high)), makeVariant("max", spell(maximum))};
}

Support budgetSupport(int64_t minimum) {
  Support out;
  out.type = Support::Type::budget_tokens;
  out.min = minimum;
  return out;
}

const std::string &modelID(const mdl::Info &model) {
  return model.modelID.empty() ? model.id : model.modelID;
}

struct ClaudeInfo {
  std::optional<std::string> family;
  int major = -1;
  int minor = 0;
  bool manual = false;
  bool always = false;
};

ClaudeInfo claudeInfo(const mdl::Info &model) {
  static const std::regex familyRegex(
      R"((?:claude-)?(opus|sonnet|haiku|fable|mythos)-(\d+)(?:[.-](\d+))?)",
      std::regex::icase);
  static const std::regex versionRegex(
      R"(claude-(\d+)(?:[.-](\d+))?-(opus|sonnet|haiku|fable|mythos))",
      std::regex::icase);
  const std::string id = modelID(model);
  std::smatch familyMatch;
  std::smatch versionMatch;
  const bool familyFirst = std::regex_search(id, familyMatch, familyRegex);
  const bool versionFirst = std::regex_search(id, versionMatch, versionRegex);
  ClaudeInfo info;
  if (familyFirst) {
    info.family = lowerAscii(familyMatch[1].str());
    info.major = std::stoi(familyMatch[2].str());
    if (familyMatch[3].matched) info.minor = std::stoi(familyMatch[3].str());
  } else if (versionFirst) {
    info.family = lowerAscii(versionMatch[3].str());
    info.major = std::stoi(versionMatch[1].str());
    if (versionMatch[2].matched) info.minor = std::stoi(versionMatch[2].str());
  }
  info.manual = (info.major == 3 && info.minor == 7) || (info.major == 4 && info.minor < 6);
  info.always = (info.family && (*info.family == "fable" || *info.family == "mythos")) ||
                lowerAscii(id).find("mythos-preview") != std::string::npos;
  return info;
}

std::optional<Overlay> manualThinking(const mdl::Info &model) {
  const int64_t tokens = std::min<int64_t>(16'000, model.limit.output - 1);
  if (tokens < 1024) return std::nullopt;
  return thinkingBudget(tokens);
}

// Forward declarations: several protocols dispatch to protocols defined later.
std::vector<mdl::Variant> openaiChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &supports);
std::vector<mdl::Variant> vertexChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &supports);
std::vector<mdl::Variant> openaiResponses(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &supports);
std::vector<mdl::Variant> openResponses(const mdl::Info &model, const Support &support,
                                        const std::vector<Support> &supports);
std::vector<mdl::Variant> googleInteractions(const mdl::Info &model, const Support &support,
                                             const std::vector<Support> &supports);
std::vector<mdl::Variant> googleInteractionsImages(const mdl::Info &model, const Support &support,
                                                   const std::vector<Support> &supports);
std::vector<mdl::Variant> cloudflareAIGateway(const mdl::Info &model, const Support &support,
                                              const std::vector<Support> &supports);
std::vector<mdl::Variant> deepseekChat(const mdl::Info &model, const Support &support,
                                       const std::vector<Support> &supports);
std::vector<mdl::Variant> nvidiaChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &supports);
std::vector<mdl::Variant> workersAIChat(const mdl::Info &model, const Support &support,
                                        const std::vector<Support> &supports);
std::vector<mdl::Variant> basetenChat(const mdl::Info &model, const Support &support,
                                      const std::vector<Support> &supports);
std::vector<mdl::Variant> deepinfraChat(const mdl::Info &model, const Support &support,
                                        const std::vector<Support> &supports);
std::vector<mdl::Variant> openaiCompatible(const mdl::Info &model, const Support &support,
                                           const std::vector<Support> &supports);
std::vector<mdl::Variant> veniceChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &supports);
std::vector<mdl::Variant> moonshotChat(const mdl::Info &model, const Support &support,
                                       const std::vector<Support> &supports);
std::vector<mdl::Variant> alibabaChat(const mdl::Info &model, const Support &support,
                                      const std::vector<Support> &supports);
std::vector<mdl::Variant> zaiChat(const mdl::Info &model, const Support &support,
                                  const std::vector<Support> &supports);
std::vector<mdl::Variant> anthropicMessages(const mdl::Info &model, const Support &support,
                                            const std::vector<Support> &supports);
std::vector<mdl::Variant> minimaxMessages(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &supports);
std::vector<mdl::Variant> moonshotMessages(const mdl::Info &model, const Support &support,
                                           const std::vector<Support> &supports);
std::vector<mdl::Variant> alibabaMessages(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &supports);
std::vector<mdl::Variant> zaiMessages(const mdl::Info &model, const Support &support,
                                      const std::vector<Support> &supports);
std::vector<mdl::Variant> gemini(const mdl::Info &model, const Support &support,
                                 const std::vector<Support> &supports);
std::vector<mdl::Variant> openrouter(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &supports);
std::vector<mdl::Variant> bedrockConverse(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &supports);
std::vector<mdl::Variant> cohere(const mdl::Info &model, const Support &support,
                                 const std::vector<Support> &supports);
std::vector<mdl::Variant> vercelGateway(const mdl::Info &model, const Support &support,
                                        const std::vector<Support> &supports);
std::vector<mdl::Variant> vercelResponses(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &supports);
std::vector<mdl::Variant> vercelMessages(const mdl::Info &model, const Support &support,
                                         const std::vector<Support> &supports);
std::vector<mdl::Variant> vercelChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &supports);
std::vector<mdl::Variant> sapAICore(const mdl::Info &model, const Support &support,
                                    const std::vector<Support> &supports);
std::vector<mdl::Variant> gitlabAnthropic(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &supports);
std::vector<mdl::Variant> gitlab(const mdl::Info &model, const Support &support,
                                 const std::vector<Support> &supports);

std::vector<mdl::Variant> openaiChat(const mdl::Info &, const Support &support,
                                     const std::vector<Support> &) {
  if (support.type != Support::Type::effort) return {};
  return efforts(valuesOr(support, defaultEfforts()),
                 [](const std::string &effort) { return reasoningEffort(effort); });
}

std::vector<mdl::Variant> vertexChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &) {
  if (support.type != Support::Type::toggle) return openaiChat(model, support, {});
  const std::string id = lowerAscii(modelID(model));
  return templateToggle(id.find("deepseek") != std::string::npos ? "thinking" : "enable_thinking");
}

Overlay responsesEffort(const std::string &effort) {
  return settingsOverlay(Json{
      {"reasoningEffort", effort},
      {"reasoningSummary", "auto"},
      {"include", Json::array({"reasoning.encrypted_content"})},
  });
}

std::vector<mdl::Variant> responseVariants(const std::vector<std::string> &values) {
  std::vector<mdl::Variant> out;
  out.reserve(values.size());
  for (const auto &value : values) {
    if (value == "disabled") {
      out.push_back(persistent());
    } else {
      out.push_back(makeVariant(value, responsesEffort(value)));
    }
  }
  return out;
}

std::vector<mdl::Variant> openaiResponses(const mdl::Info &, const Support &support,
                                          const std::vector<Support> &) {
  if (support.type != Support::Type::effort) return {};
  return responseVariants(valuesOr(support, {"none", "minimal", "low", "medium", "high", "xhigh"}));
}

std::vector<mdl::Variant> openResponses(const mdl::Info &, const Support &support,
                                        const std::vector<Support> &) {
  if (support.type != Support::Type::effort) return {};
  return responseVariants(valuesOr(support, defaultEfforts()));
}

std::vector<mdl::Variant> googleInteractions(const mdl::Info &, const Support &support,
                                             const std::vector<Support> &supports) {
  const bool toggleOnly =
      support.type == Support::Type::toggle &&
      std::all_of(supports.begin(), supports.end(),
                  [](const Support &item) { return item.type == Support::Type::toggle; });
  if (toggleOnly) {
    return toggle(settingsOverlay(Json{{"thinkingLevel", "minimal"}}),
                  settingsOverlay(Json{{"thinkingLevel", "high"}, {"thinkingSummaries", "auto"}}));
  }
  if (support.type != Support::Type::effort) return {};
  return efforts(valuesOr(support, defaultEfforts()), [](const std::string &effort) {
    return settingsOverlay(
        Json{{"thinkingLevel", effort}, {"thinkingSummaries", "auto"}});
  });
}

std::vector<mdl::Variant> googleInteractionsImages(const mdl::Info &, const Support &support,
                                                   const std::vector<Support> &supports) {
  const bool toggleOnly =
      support.type == Support::Type::toggle &&
      std::all_of(supports.begin(), supports.end(),
                  [](const Support &item) { return item.type == Support::Type::toggle; });
  if (toggleOnly) {
    return toggle(settingsOverlay(Json{{"generation_config", Json{{"thinking_level", "minimal"}}}}),
                  settingsOverlay(Json{{"generation_config", Json{{"thinking_level", "high"}}}}));
  }
  if (support.type != Support::Type::effort) return {};
  return efforts(valuesOr(support, defaultEfforts()), [](const std::string &effort) {
    return settingsOverlay(Json{{"generation_config", Json{{"thinking_level", effort}}}});
  });
}

std::vector<mdl::Variant> cloudflareAIGateway(const mdl::Info &model, const Support &support,
                                              const std::vector<Support> &supports) {
  const std::string &id = modelID(model);
  if (id.starts_with("openai/")) return openaiResponses(model, support, supports);
  if (id.starts_with("anthropic/")) return anthropicMessages(model, support, supports);
  return openaiChat(model, support, supports);
}

std::vector<mdl::Variant> deepseekChat(const mdl::Info &, const Support &support,
                                       const std::vector<Support> &) {
  switch (support.type) {
    case Support::Type::effort:
      return efforts(valuesOr(support, {"low", "high", "max"}), [](const std::string &effort) {
        if (effort == "none") return thinkingBody("disabled");
        return spread(reasoningEffort(effort), thinkingBody("enabled"));
      });
    case Support::Type::toggle:
      return toggle(thinkingBody("disabled"), thinkingBody("enabled"));
    case Support::Type::budget_tokens:
      return {};
  }
  return {};
}

std::vector<mdl::Variant> nvidiaChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &) {
  const std::string id = lowerAscii(modelID(model));
  if (id.find("deepseek-v4") != std::string::npos) {
    if (support.type == Support::Type::toggle) return templateToggle("thinking");
    if (support.type != Support::Type::effort) return {};
    return efforts(valuesOr(support, {"none", "high", "max"}), [](const std::string &effort) {
      if (effort == "none") return chatTemplate(Json{{"thinking", false}});
      return chatTemplate(Json{{"thinking", true}, {"reasoning_effort", effort}});
    });
  }
  if (id.find("kimi-k2.6") != std::string::npos || id.find("kimi-k2-6") != std::string::npos) {
    return templateToggle("thinking");
  }
  if (id.find("kimi-k3") != std::string::npos) {
    if (support.type == Support::Type::toggle) return templateToggle("thinking");
    if (support.type != Support::Type::effort) return {};
    return efforts(valuesOr(support, {"low", "high", "max"}), reasoningEffort);
  }
  if (id.find("minimax-m3") != std::string::npos) {
    return toggle(chatTemplate(Json{{"thinking_mode", "disabled"}}),
                  chatTemplate(Json{{"thinking_mode", "enabled"}}));
  }
  if (id.find("glm") != std::string::npos) {
    return toggle(chatTemplate(Json{{"enable_thinking", false}}),
                  chatTemplate(Json{{"enable_thinking", true}, {"clear_thinking", false}}));
  }
  const bool toggleOnly = id.find("qwen") != std::string::npos || id.find("gemma") != std::string::npos ||
                          id.find("nemotron") != std::string::npos;
  switch (support.type) {
    case Support::Type::effort:
      if (toggleOnly && !support.values.has_value()) return templateToggle("enable_thinking");
      return openaiChat(model, support, {});
    case Support::Type::toggle:
      return templateToggle("enable_thinking");
    case Support::Type::budget_tokens:
      return budgets(model, support, [](int64_t tokens) {
        Json body = Json::object();
        body["chat_template_kwargs"] = Json{{"enable_thinking", true}};
        body["reasoning_budget"] = tokens;
        return bodyOverlay(std::move(body));
      });
  }
  return {};
}

// Workers AI ignores or rejects `reasoning_effort: "none"` on most models.
// Kimi's chat template reads `thinking`; the others read `enable_thinking`,
// so both are sent.
Overlay workersAITemplate(bool enabled) {
  return bodyOverlay(Json{{"chat_template_kwargs",
                           Json{{"enable_thinking", enabled}, {"thinking", enabled}}}});
}

std::vector<mdl::Variant> workersAIChat(const mdl::Info &, const Support &support,
                                        const std::vector<Support> &) {
  switch (support.type) {
    case Support::Type::effort:
      return efforts(valuesOr(support, defaultEfforts()), [](const std::string &effort) {
        if (effort == "none") return workersAITemplate(false);
        return reasoningEffort(effort);
      });
    case Support::Type::toggle:
      return toggle(workersAITemplate(false), workersAITemplate(true));
    case Support::Type::budget_tokens:
      return {};
  }
  return {};
}

Overlay basetenTemplate(bool enableThinking) {
  return bodyOverlay(Json{{"chat_template_args", Json{{"enable_thinking", enableThinking}}}});
}

std::vector<mdl::Variant> basetenChat(const mdl::Info &model, const Support &support,
                                      const std::vector<Support> &) {
  const std::string id = lowerAscii(modelID(model));
  switch (support.type) {
    case Support::Type::effort: {
      const bool glm = id.find("glm-5.2") != std::string::npos ||
                       id.find("glm-5-2") != std::string::npos ||
                       id.find("glm-5p2") != std::string::npos;
      return efforts(valuesOr(support, defaultEfforts()), [&](const std::string &effort) {
        Overlay out = reasoningEffort(effort);
        if (glm) out = spread(out, basetenTemplate(effort != "none"));
        if (id.find("deepseek-v4-pro-0813") != std::string::npos && effort != "none") {
          out = spread(out, thinkingBody("enabled"));
        }
        return out;
      });
    }
    case Support::Type::toggle:
      return toggle(basetenTemplate(false), basetenTemplate(true));
    case Support::Type::budget_tokens:
      return {};
  }
  return {};
}

std::vector<mdl::Variant> deepinfraChat(const mdl::Info &model, const Support &support,
                                        const std::vector<Support> &) {
  static const std::regex fixed(R"(kimi[-.]?k2[.-]7-code)", std::regex::icase);
  if (std::regex_search(modelID(model), fixed)) return {};
  switch (support.type) {
    case Support::Type::effort:
      return efforts(valuesOr(support, defaultEfforts()), reasoningEffort);
    case Support::Type::toggle:
      return toggle(bodyOverlay(Json{{"reasoning", Json{{"enabled", false}}}}),
                    bodyOverlay(Json{{"reasoning", Json{{"enabled", true}}}}));
    case Support::Type::budget_tokens:
      return {};
  }
  return {};
}

std::vector<mdl::Variant> openaiCompatible(const mdl::Info &model, const Support &support,
                                           const std::vector<Support> &) {
  if (model.providerID == "nvidia") return nvidiaChat(model, support, {});
  return openaiChat(model, support, {});
}

std::vector<mdl::Variant> veniceChat(const mdl::Info &, const Support &support,
                                     const std::vector<Support> &) {
  if (support.type == Support::Type::effort) {
    return efforts(valuesOr(support, defaultEfforts()), reasoningEffort);
  }
  if (support.type == Support::Type::toggle) {
    return toggle(reasoningEnabled(false), reasoningEnabled(true));
  }
  return {};
}

std::vector<mdl::Variant> moonshotChat(const mdl::Info &model, const Support &support,
                                       const std::vector<Support> &) {
  const std::string id = lowerAscii(modelID(model));
  const bool toggleable = id.find("k2.5") != std::string::npos || id.find("k2-5") != std::string::npos ||
                          id.find("k2.6") != std::string::npos ||
                          id.find("k2-6") != std::string::npos;
  const bool fixed = id.find("k2-thinking") != std::string::npos ||
                     id.find("k2.7-code") != std::string::npos ||
                     id.find("k2-7-code") != std::string::npos;
  if (fixed) return {};
  if (toggleable &&
      (support.type == Support::Type::toggle ||
       (support.type == Support::Type::effort && !support.values.has_value()))) {
    return toggle(thinking("disabled"), thinking("enabled"));
  }
  if (toggleable || support.type != Support::Type::effort) return {};
  return efforts(valuesOr(support, {"low", "high", "max"}), reasoningEffort);
}

std::vector<mdl::Variant> alibabaChat(const mdl::Info &model, const Support &support,
                                      const std::vector<Support> &) {
  const std::string id = lowerAscii(modelID(model));
  const bool fixed = id.find("-thinking") != std::string::npos ||
                     id.find("qwq") != std::string::npos ||
                     id.find("deepseek-r1") != std::string::npos ||
                     id.find("minimax-m2") != std::string::npos;
  switch (support.type) {
    case Support::Type::effort: {
      if (fixed && !support.values.has_value()) return {};
      const bool hosted = id.find("glm") != std::string::npos || id.find("deepseek") != std::string::npos;
      const std::vector<std::string> fallback = hosted ? std::vector<std::string>{"high", "max"}
                                                       : std::vector<std::string>{"low", "medium", "xhigh"};
      return efforts(valuesOr(support, fallback), [](const std::string &effort) {
        if (effort == "none") return enableThinking(false);
        return settingsOverlay(Json{{"enableThinking", true}, {"reasoningEffort", effort}});
      });
    }
    case Support::Type::toggle:
      return toggle(enableThinking(false), enableThinking(true));
    case Support::Type::budget_tokens:
      return budgets(
          model, support,
          [](int64_t tokens) {
            return settingsOverlay(Json{{"enableThinking", true}, {"thinkingBudget", tokens}});
          },
          ALIBABA_THINKING_BUDGET_MAX);
  }
  return {};
}

std::vector<mdl::Variant> zaiChat(const mdl::Info &model, const Support &support,
                                  const std::vector<Support> &) {
  static const std::regex versionRegex(R"(glm-?(\d+)(?:(?:[.-]|p)(\d+))?)");
  const std::string id = lowerAscii(modelID(model));
  std::smatch version;
  std::optional<int> major;
  int minor = 0;
  if (std::regex_search(id, version, versionRegex)) {
    major = std::stoi(version[1].str());
    if (version[2].matched) minor = std::stoi(version[2].str());
  }
  const bool coding = model.package && model.package->find("zai-coding-plan") != std::string::npos;
  const bool latest = coding || !major || *major > 5 || (*major == 5 && minor >= 3);
  const bool effort = major && *major == 5 && minor == 2;
  if (support.type == Support::Type::toggle ||
      (!latest && !effort && support.type == Support::Type::effort && !support.values.has_value())) {
    if (latest) return {};
    return toggle(thinking("disabled"), thinking("enabled", Json{{"clear_thinking", false}}));
  }
  if (support.type != Support::Type::effort) return {};
  const std::vector<std::string> fallback =
      latest ? std::vector<std::string>{"low", "high", "max"} : std::vector<std::string>{"high", "max"};
  return efforts(valuesOr(support, fallback), [](const std::string &value) {
    if (value == "none" || value == "minimal") return thinking("disabled");
    return settingsOverlay(Json{
        {"thinking", Json{{"type", "enabled"}, {"clear_thinking", false}}},
        {"reasoningEffort", value},
    });
  });
}

std::vector<mdl::Variant> anthropicMessages(const mdl::Info &model, const Support &support,
                                            const std::vector<Support> &) {
  const ClaudeInfo info = claudeInfo(model);
  const bool opus45 =
      info.family && *info.family == "opus" && info.major == 4 && info.minor == 5;
  switch (support.type) {
    case Support::Type::effort: {
      if (info.manual && !opus45) return anthropicMessages(model, budgetSupport(1024), {});
      std::optional<Overlay> enabled;
      if (opus45) {
        enabled = manualThinking(model);
      } else {
        enabled = settingsOverlay(Json{{"thinking", adaptiveThinking()}});
      }
      if (!enabled) return {};
      const std::vector<std::string> defaults =
          info.major == 4 && info.minor == 6
              ? std::vector<std::string>{"low", "medium", "high", "max"}
              : std::vector<std::string>{"low", "medium", "high", "xhigh", "max"};
      std::vector<std::string> values = valuesOr(support, defaults);
      if (info.always) {
        values.erase(std::remove(values.begin(), values.end(), "none"), values.end());
      }
      return efforts(values, [&](const std::string &effort) {
        if (effort == "none") return thinking("disabled");
        Json merged = enabled->settings ? mergeJson(*enabled->settings, Json{{"effort", effort}})
                                        : Json{{"effort", effort}};
        return settingsOverlay(std::move(merged));
      });
    }
    case Support::Type::toggle: {
      if (info.always) return {};
      std::optional<Overlay> enabled;
      if (info.manual) {
        enabled = manualThinking(model);
      } else {
        enabled = settingsOverlay(Json{{"thinking", adaptiveThinking()}});
      }
      if (!enabled) return {};
      return toggle(thinking("disabled"), *enabled);
    }
    case Support::Type::budget_tokens:
      return budgets(model, support, thinkingBudget, ANTHROPIC_OUTPUT_TOKEN_MAX);
  }
  return {};
}

std::vector<mdl::Variant> minimaxMessages(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &) {
  static const std::regex fixed(R"(minimax[-.]?m2(?:[.-]|$))", std::regex::icase);
  if (std::regex_search(modelID(model), fixed)) return {};
  const bool configurable =
      support.type == Support::Type::toggle ||
      (support.type == Support::Type::effort && !support.values.has_value());
  if (!configurable) return {};
  return toggle(thinking("disabled"), thinking("adaptive"));
}

std::vector<mdl::Variant> moonshotMessages(const mdl::Info &model, const Support &support,
                                           const std::vector<Support> &) {
  static const std::regex fixed(R"(kimi[-.]?k2)", std::regex::icase);
  if (support.type != Support::Type::effort || std::regex_search(modelID(model), fixed)) return {};
  return efforts(valuesOr(support, {"low", "high", "max"}),
                 [](const std::string &effort) {
                   return settingsOverlay(Json{{"effort", effort}});
                 });
}

std::vector<mdl::Variant> alibabaMessages(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &) {
  const std::string id = lowerAscii(modelID(model));
  switch (support.type) {
    case Support::Type::effort: {
      const bool hosted = id.find("glm") != std::string::npos || id.find("deepseek") != std::string::npos;
      const std::vector<std::string> fallback = hosted ? std::vector<std::string>{"high", "max"}
                                                       : std::vector<std::string>{"low", "medium", "xhigh"};
      return efforts(valuesOr(support, fallback), [](const std::string &effort) {
        if (effort == "none") return thinking("disabled");
        Json thinkingSettings = *thinking("enabled").settings;
        return settingsOverlay(mergeJson(thinkingSettings, Json{{"effort", effort}}));
      });
    }
    case Support::Type::toggle:
      return toggle(thinking("disabled"), thinking("enabled"));
    case Support::Type::budget_tokens:
      return budgets(model, support, thinkingBudget, ALIBABA_THINKING_BUDGET_MAX);
  }
  return {};
}

std::vector<mdl::Variant> zaiMessages(const mdl::Info &model, const Support &support,
                                      const std::vector<Support> &) {
  const std::string id = lowerAscii(modelID(model));
  const bool forced = id.find("glm-5.3") != std::string::npos ||
                      id.find("glm-5-3") != std::string::npos ||
                      id.find("glm-5p3") != std::string::npos;
  switch (support.type) {
    case Support::Type::effort: {
      const std::vector<std::string> fallback =
          forced ? std::vector<std::string>{"low", "high", "max"} : std::vector<std::string>{"high", "max"};
      return efforts(valuesOr(support, fallback), [](const std::string &effort) {
        const std::string type = effort == "none" || effort == "minimal" ? "disabled" : "enabled";
        Json thinkingSettings = *thinking(type).settings;
        return settingsOverlay(mergeJson(thinkingSettings, Json{{"effort", effort}}));
      });
    }
    case Support::Type::toggle:
      return forced ? std::vector<mdl::Variant>{} : toggle(thinking("disabled"), thinking("enabled"));
    case Support::Type::budget_tokens:
      return {};
  }
  return {};
}

std::vector<mdl::Variant> gemini(const mdl::Info &model, const Support &support,
                                 const std::vector<Support> &) {
  switch (support.type) {
    case Support::Type::effort:
      return efforts(valuesOr(support, defaultEfforts()), [](const std::string &effort) {
        return settingsOverlay(Json{
            {"thinkingConfig", Json{{"includeThoughts", true}, {"thinkingLevel", effort}}},
        });
      });
    case Support::Type::toggle:
      return toggle(
          settingsOverlay(Json{{"thinkingConfig",
                                Json{{"includeThoughts", false}, {"thinkingBudget", 0}}}}),
          settingsOverlay(Json{{"thinkingConfig",
                                Json{{"includeThoughts", true}, {"thinkingBudget", -1}}}}));
    case Support::Type::budget_tokens:
      return budgets(model, support, [](int64_t tokens) {
        return settingsOverlay(Json{
            {"thinkingConfig", Json{{"includeThoughts", true}, {"thinkingBudget", tokens}}},
        });
      });
  }
  return {};
}

std::vector<mdl::Variant> openrouter(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &) {
  switch (support.type) {
    case Support::Type::effort:
      return efforts(valuesOr(support, defaultEfforts()), [](const std::string &effort) {
        return settingsOverlay(Json{{"reasoning", Json{{"effort", effort}}}});
      });
    case Support::Type::toggle:
      return toggle(reasoningEnabled(false), reasoningEnabled(true));
    case Support::Type::budget_tokens:
      return budgets(model, support, [](int64_t tokens) {
        return settingsOverlay(Json{{"reasoning", Json{{"max_tokens", tokens}}}});
      });
  }
  return {};
}

std::vector<mdl::Variant> bedrockConverse(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &) {
  const std::string &id = modelID(model);
  const bool claude = id.find("anthropic") != std::string::npos;
  const auto fields = [](const Json &value) {
    return bodyOverlay(Json{{"additionalModelRequestFields", value}});
  };
  switch (support.type) {
    case Support::Type::effort:
      return efforts(valuesOr(support, defaultEfforts()), [&](const std::string &effort) {
        if (claude) {
          Json value = Json::object();
          if (!claudeInfo(model).manual) value["thinking"] = adaptiveThinking();
          value["output_config"] = Json{{"effort", effort}};
          return fields(value);
        }
        if (id.find("openai.gpt-oss") != std::string::npos) {
          return fields(Json{{"reasoning_effort", effort}});
        }
        if (id.find("openai.") != std::string::npos || id.find("xai.") != std::string::npos) {
          return fields(Json{{"reasoning", Json{{"effort", effort}}}});
        }
        return fields(Json{{"reasoningConfig",
                            Json{{"type", "enabled"}, {"maxReasoningEffort", effort}}}});
      });
    case Support::Type::toggle:
      if (claude) {
        return toggle(fields(Json{{"thinking", Json{{"type", "disabled"}}}}),
                      fields(Json{{"thinking", adaptiveThinking()}}));
      }
      return toggle(
          fields(Json{{"reasoningConfig", Json{{"type", "disabled"}}}}),
          fields(Json{{"reasoningConfig", Json{{"type", "enabled"}}}}));
    case Support::Type::budget_tokens:
      return budgets(
          model, support,
          [&](int64_t tokens) {
            if (claude) return thinkingBudget(tokens);
            return fields(Json{
                {"reasoningConfig", Json{{"type", "enabled"}, {"budgetTokens", tokens}}},
            });
          },
          claude ? ANTHROPIC_OUTPUT_TOKEN_MAX : model.limit.output);
  }
  return {};
}

std::vector<mdl::Variant> cohere(const mdl::Info &model, const Support &support,
                                 const std::vector<Support> &) {
  switch (support.type) {
    case Support::Type::effort:
      return {};
    case Support::Type::toggle:
      return toggle(thinking("disabled"), thinking("enabled"));
    case Support::Type::budget_tokens:
      return budgets(model, support, [](int64_t tokens) {
        return thinking("enabled", Json{{"tokenBudget", tokens}});
      });
  }
  return {};
}

std::vector<mdl::Variant> vercelGateway(const mdl::Info &model, const Support &support,
                                        const std::vector<Support> &supports) {
  const std::string &id = modelID(model);
  if (id.starts_with("openai/gpt-")) return openaiResponses(model, support, supports);
  if (id.starts_with("spacexai/grok-")) return openResponses(model, support, supports);
  return vercelMessages(model, support, supports);
}

std::vector<mdl::Variant> vercelResponses(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &supports) {
  return modelID(model).starts_with("openai/gpt-") ? openaiResponses(model, support, supports)
                                                   : openResponses(model, support, supports);
}

std::vector<mdl::Variant> vercelMessages(const mdl::Info &model, const Support &support,
                                         const std::vector<Support> &supports) {
  return modelID(model).starts_with("anthropic/") ? anthropicMessages(model, support, supports)
                                                  : vercelChat(model, support, supports);
}

std::vector<mdl::Variant> vercelChat(const mdl::Info &model, const Support &support,
                                     const std::vector<Support> &supports) {
  switch (support.type) {
    case Support::Type::effort:
      return openaiChat(model, support, supports);
    case Support::Type::toggle:
      return toggle(thinking("disabled"), thinking("adaptive"));
    case Support::Type::budget_tokens:
      return budgets(model, support, thinkingBudget,
                     modelID(model).starts_with("alibaba/") ? ALIBABA_THINKING_BUDGET_MAX
                                                            : model.limit.output);
  }
  return {};
}

std::vector<mdl::Variant> sapAICore(const mdl::Info &model, const Support &support,
                                    const std::vector<Support> &) {
  const std::string &id = modelID(model);
  const auto sap = [](const Json &modelParams) {
    return settingsOverlay(Json{{"modelParams", modelParams}});
  };
  switch (support.type) {
    case Support::Type::effort:
      return efforts(valuesOr(support, defaultEfforts()), [&](const std::string &effort) {
        if (id.find("anthropic") != std::string::npos) {
          Json additional = Json::object();
          if (!claudeInfo(model).manual) additional["thinking"] = adaptiveThinking();
          additional["output_config"] = Json{{"effort", effort}};
          return sap(Json{{"additionalModelRequestFields", additional}});
        }
        if (id.find("gemini") != std::string::npos) {
          return sap(Json{
              {"thinkingConfig", Json{{"includeThoughts", true}, {"thinkingLevel", effort}}},
          });
        }
        if (id.find("amazon--nova") != std::string::npos) {
          return sap(Json{{"additionalModelRequestFields",
                           Json{{"output_config", Json{{"effort", effort}}}}}});
        }
        return sap(Json{{"reasoning_effort", effort}});
      });
    case Support::Type::toggle:
      if (id.find("gemini") != std::string::npos) {
        return toggle(
            sap(Json{{"thinkingConfig", Json{{"includeThoughts", false}, {"thinkingBudget", 0}}}}),
            sap(Json{{"thinkingConfig", Json{{"includeThoughts", true}, {"thinkingBudget", -1}}}}));
      }
      if (id.find("cohere") != std::string::npos) {
        return toggle(sap(Json{{"thinking", Json{{"type", "disabled"}}}}),
                      sap(Json{{"thinking", Json{{"type", "enabled"}}}}));
      }
      if (id.find("amazon--nova") != std::string::npos) {
        return toggle(
            sap(Json{{"additionalModelRequestFields",
                      Json{{"thinking", Json{{"type", "disabled"}}}}}}),
            sap(Json{{"additionalModelRequestFields",
                      Json{{"thinking", Json{{"type", "enabled"}}}}}}));
      }
      if (id.find("anthropic") != std::string::npos) {
        return toggle(
            sap(Json{{"additionalModelRequestFields",
                      Json{{"thinking", Json{{"type", "disabled"}}}}}}),
            sap(Json{{"additionalModelRequestFields",
                      Json{{"thinking", adaptiveThinking()}}}}));
      }
      return {};
    case Support::Type::budget_tokens:
      if (id.find("anthropic") != std::string::npos) {
        return budgets(
            model, support,
            [&](int64_t tokens) {
              return sap(Json{{"additionalModelRequestFields",
                               Json{{"thinking",
                                     Json{{"type", "enabled"}, {"budget_tokens", tokens}}}}}});
            },
            ANTHROPIC_OUTPUT_TOKEN_MAX);
      }
      if (id.find("gemini") != std::string::npos) {
        return budgets(model, support, [&](int64_t tokens) {
          return sap(Json{
              {"thinkingConfig", Json{{"includeThoughts", true}, {"thinkingBudget", tokens}}},
          });
        });
      }
      if (id.find("cohere") != std::string::npos) {
        return budgets(model, support, [&](int64_t tokens) {
          return sap(Json{{"thinking", Json{{"type", "enabled"}, {"token_budget", tokens}}}});
        });
      }
      return {};
  }
  return {};
}

// gitlab-ai-provider reads `providerOptions.gitlab.thinking` (Anthropic) and
// `providerOptions.gitlab.reasoningEffort` (OpenAI Chat and Responses). Its
// adaptive thinking config carries the effort inline and always requests
// summarized display.
std::vector<mdl::Variant> gitlabAnthropic(const mdl::Info &model, const Support &support,
                                          const std::vector<Support> &) {
  const ClaudeInfo info = claudeInfo(model);
  const auto adaptive = [](const std::string &effort) {
    return thinking("adaptive", Json{{"effort", effort}});
  };
  switch (support.type) {
    case Support::Type::effort: {
      if (info.manual) return gitlabAnthropic(model, budgetSupport(1024), {});
      const std::vector<std::string> defaults =
          info.major == 4 && info.minor == 6
              ? std::vector<std::string>{"low", "medium", "high", "max"}
              : std::vector<std::string>{"low", "medium", "high", "xhigh", "max"};
      return efforts(valuesOr(support, defaults), [&](const std::string &effort) {
        if (effort == "none") return thinking("disabled");
        return adaptive(effort);
      });
    }
    case Support::Type::toggle: {
      if (info.always) return {};
      std::optional<Overlay> enabled;
      if (info.manual) {
        enabled = manualThinking(model);
      } else {
        enabled = adaptive("high");
      }
      if (!enabled) return {};
      return toggle(thinking("disabled"), *enabled);
    }
    case Support::Type::budget_tokens:
      return budgets(model, support, thinkingBudget, ANTHROPIC_OUTPUT_TOKEN_MAX);
  }
  return {};
}

std::vector<mdl::Variant> gitlab(const mdl::Info &model, const Support &support,
                                 const std::vector<Support> &supports) {
  const std::string id = lowerAscii(modelID(model));
  if (id.starts_with("duo-workflow")) return {};
  if (claudeInfo(model).family) return gitlabAnthropic(model, support, supports);
  if (id.find("gpt") != std::string::npos || id.find("codex") != std::string::npos) {
    return openaiChat(model, support, supports);
  }
  return {};
}

using Protocol = std::vector<mdl::Variant> (*)(const mdl::Info &, const Support &,
                                               const std::vector<Support> &);

const std::map<std::string, Protocol> &apiProtocols() {
  static const std::map<std::string, Protocol> value = {
      {"chat-completions", openaiChat},
      {"responses", openaiResponses},
      {"messages", anthropicMessages},
      {"generate-content", gemini},
      {"google-images", gemini},
      {"interactions", googleInteractions},
      {"interactions-images", googleInteractionsImages},
      {"mistral-chat", openaiChat},
      {"converse", bedrockConverse},
      {"cohere-chat", cohere},
  };
  return value;
}

const std::map<std::string, Protocol> &providerApiProtocols() {
  static const std::map<std::string, Protocol> value = {
      {"alibaba:chat-completions", alibabaChat},
      {"alibaba:messages", alibabaMessages},
      {"baseten:chat-completions", basetenChat},
      {"cloudflare-ai-gateway:chat-completions", cloudflareAIGateway},
      {"cloudflare-workers-ai:chat-completions", workersAIChat},
      {"deepinfra:chat-completions", deepinfraChat},
      {"deepseek:chat-completions", deepseekChat},
      {"digitalocean:responses", openResponses},
      {"google-vertex:chat-completions", vertexChat},
      {"google-vertex:responses", openResponses},
      {"minimax:messages", minimaxMessages},
      {"moonshotai:chat-completions", moonshotChat},
      {"moonshotai:messages", moonshotMessages},
      {"openai-compatible:chat-completions", openaiCompatible},
      {"openai-compatible:responses", openResponses},
      {"openrouter:chat-completions", openrouter},
      {"openrouter:responses", openResponses},
      {"venice:chat-completions", veniceChat},
      {"venice:responses", openResponses},
      {"vercel-ai-gateway:chat-completions", vercelChat},
      {"vercel-ai-gateway:messages", vercelMessages},
      {"vercel-ai-gateway:responses", vercelResponses},
      {"xai:responses", openResponses},
      {"zai:chat-completions", zaiChat},
      {"zai-coding-plan:chat-completions", zaiChat},
      {"zai-coding-plan:messages", zaiMessages},
  };
  return value;
}

const std::map<std::string, Protocol> &aisdkProtocols() {
  static const std::map<std::string, Protocol> value = [] {
    std::map<std::string, Protocol> out;
    out[aisdk_native::aisdk("venice-ai-sdk-provider")] = veniceChat;
    out[aisdk_native::aisdk("@ai-sdk/gateway")] = vercelGateway;
    for (const auto &name : aisdk_native::sapAiCorePackages()) {
      out[aisdk_native::aisdk(name)] = sapAICore;
    }
    out[aisdk_native::aisdk("gitlab-ai-provider")] = gitlab;
    return out;
  }();
  return value;
}

// Default variant protocol by `@opencode/ai` API name; derived automatically
// for every bundled entrypoint. Provider-specific dialects and package
// overrides take precedence.
std::optional<Protocol> protocolFor(const std::string &specifier) {
  if (specifier == "@opencode/ai/providers/opencode") return std::nullopt;
  if (specifier == "@opencode/ai/providers/vercel-ai-gateway") return Protocol{vercelGateway};
  if (const auto spec = provider_package_metadata::get(specifier)) {
    const auto &specific = providerApiProtocols();
    const auto providerProtocol = specific.find(spec->provider + ":" + spec->api);
    if (providerProtocol != specific.end()) return providerProtocol->second;
    const auto &api = apiProtocols();
    const auto apiProtocol = api.find(spec->api);
    if (apiProtocol != api.end()) return apiProtocol->second;
    return std::nullopt;
  }
  const auto &sdk = aisdkProtocols();
  const auto sdkProtocol = sdk.find(specifier);
  if (sdkProtocol != sdk.end()) return sdkProtocol->second;
  return std::nullopt;
}

}  // namespace

std::vector<Support> supports(const cfg_provider::Reasoning &reasoning) {
  const auto *supported = std::get_if<cfg_provider::ReasoningSupported>(&reasoning);
  if (!supported) return {};
  std::vector<Support> out;
  if (supported->toggle.value_or(false)) {
    Support toggleSupport;
    toggleSupport.type = Support::Type::toggle;
    out.push_back(std::move(toggleSupport));
  }
  if (supported->effort) {
    Support effortSupport;
    effortSupport.type = Support::Type::effort;
    std::vector<std::string> values;
    for (const auto &value : *supported->effort) {
      if (value != "default") values.push_back(value);
    }
    effortSupport.values = std::move(values);
    out.push_back(std::move(effortSupport));
  }
  if (supported->budget) {
    Support budget;
    budget.type = Support::Type::budget_tokens;
    budget.min = supported->budget->min;
    budget.max = supported->budget->max;
    out.push_back(std::move(budget));
  }
  return out;
}

std::vector<mdl::Variant> resolve(const mdl::Info &model, const std::vector<Support> &supportList) {
  const std::optional<Protocol> protocol =
      model.package ? protocolFor(*model.package) : std::nullopt;
  if (!protocol) return {};
  const bool hasToggle =
      std::any_of(supportList.begin(), supportList.end(),
                  [](const Support &support) { return support.type == Support::Type::toggle; });
  std::vector<mdl::Variant> toggleVariants;
  if (hasToggle) {
    const Support toggleSupport{.type = Support::Type::toggle};
    toggleVariants = (*protocol)(model, toggleSupport, supportList);
  }
  const Support *effort = nullptr;
  const Support *budget = nullptr;
  for (const auto &support : supportList) {
    if (support.type == Support::Type::effort) {
      effort = &support;
      break;
    }
  }
  for (const auto &support : supportList) {
    if (support.type == Support::Type::budget_tokens) {
      budget = &support;
      break;
    }
  }
  std::vector<mdl::Variant> main;
  if (effort) {
    main = (*protocol)(model, *effort, supportList);
  } else if (budget) {
    main = (*protocol)(model, *budget, supportList);
  } else {
    main = toggleVariants;
  }
  std::vector<mdl::Variant> variants;
  for (const auto &variant : toggleVariants) {
    if (variant.id == "none") variants.push_back(variant);
  }
  variants.insert(variants.end(), main.begin(), main.end());
  std::vector<mdl::Variant> deduped;
  for (const auto &variant : variants) {
    const bool seen = std::any_of(deduped.begin(), deduped.end(),
                                  [&](const mdl::Variant &other) { return other.id == variant.id; });
    if (!seen) deduped.push_back(variant);
  }
  return deduped;
}

mdl::Variant persistent() { return makeVariant("persistent", responsesEffort("disabled")); }

}  // namespace lazycode::ai::variant
