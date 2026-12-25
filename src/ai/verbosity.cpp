#include "ai/verbosity.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <set>
#include <string>

namespace lazycode::ai::verbosity {
namespace {

std::string lowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return value;
}

const std::set<std::string> &directPackages() {
  static const std::set<std::string> values = {
      "@opencode/ai/providers/openai",
      "@opencode/ai/providers/openai/responses",
      "@opencode/ai/providers/azure",
      "@opencode/ai/providers/azure/responses",
  };
  return values;
}

const std::set<std::string> &gatewayPackages() {
  static const std::set<std::string> values = {
      "@opencode/ai/providers/cloudflare-ai-gateway",
      "@opencode/ai/providers/vercel-ai-gateway",
      "@ai-sdk/gateway",
  };
  return values;
}

}  // namespace

bool supportsVerbosity(std::string_view id) {
  if (id.find("gpt-6") != std::string_view::npos) return true;
  if (id.find("-chat") != std::string_view::npos || id.find("-image") != std::string_view::npos) return false;
  // New GPT-5 minor versions remain unset until their support is known.
  static const std::regex minor(R"((?:^|[/.])gpt-5\.[1-6](?:[.:-]|$))");
  static const std::regex base(R"((?:^|[/.])gpt-5(?:-(?:mini|nano)(?:[.:-]|$)|$))");
  const std::string value(id);
  return std::regex_search(value, minor) || std::regex_search(value, base);
}

std::optional<std::string> openAIModelID(const schema::model::Info &model) {
  const std::string id = lowerAscii(model.modelID);
  const std::string package = model.package.value_or("");
  if (directPackages().contains(package)) return id;
  if (package == "@opencode/ai/providers/amazon-bedrock/mantle/responses" && id.starts_with("openai.")) {
    return id.substr(std::string("openai.").size());
  }
  if (gatewayPackages().contains(package) && id.starts_with("openai/")) {
    return id.substr(std::string("openai/").size());
  }
  return std::nullopt;
}

bool applyHook(const schema::model::Info &model,
               const std::optional<schema::model::VariantID> &variant,
               schema::Json &options) {
  if (options.is_object() && options.contains("textVerbosity")) return false;
  const auto id = openAIModelID(model);
  if (!id || !supportsVerbosity(*id)) return false;
  if (model.settings && model.settings->rest.contains("textVerbosity")) return false;
  if (variant) {
    const auto found = std::find_if(model.variants.begin(), model.variants.end(), [&](const auto &item) {
      return item.id == *variant;
    });
    if (found != model.variants.end() && found->settings &&
        found->settings->rest.contains("textVerbosity")) {
      return false;
    }
  }
  if (!options.is_object()) options = schema::Json::object();
  options["textVerbosity"] = "low";
  return true;
}

}  // namespace lazycode::ai::verbosity
