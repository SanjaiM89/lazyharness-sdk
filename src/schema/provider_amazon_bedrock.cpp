#include "schema/provider_amazon_bedrock.hpp"

#include <algorithm>

namespace lazycode::schema::provider_amazon_bedrock {

namespace {

bool isSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

std::string trim(std::string_view value) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end && isSpace(value[begin])) ++begin;
  while (end > begin && isSpace(value[end - 1])) --end;
  return std::string(value.substr(begin, end - begin));
}

bool truthy(const std::optional<std::string> &value) { return value && !value->empty(); }

std::optional<std::string> stringField(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

Json mergeObjects(const Json &base, const Json &overlay) {
  Json out = base.is_object() ? base : Json::object();
  if (overlay.is_object()) {
    for (const auto &[key, value] : overlay.items()) out[key] = value;
  }
  return out;
}

void appendSections(const std::optional<std::string> &content, bool credentialsFile,
                    std::vector<std::string> &sections) {
  if (!content) return;
  const std::string &text = *content;
  size_t position = 0;
  while (position < text.size()) {
    size_t lineEnd = text.find_first_of("\r\n", position);
    if (lineEnd == std::string::npos) lineEnd = text.size();
    size_t cursor = position;
    while (cursor < lineEnd && isSpace(text[cursor])) ++cursor;
    if (cursor < lineEnd && text[cursor] == '[') {
      size_t close = cursor + 1;
      while (close < lineEnd && text[close] != ']') ++close;
      if (close < lineEnd && close > cursor + 1) {
        const std::string section = trim(std::string_view(text).substr(cursor + 1, close - cursor - 1));
        if (credentialsFile || section == "default") {
          sections.push_back(section);
        } else if (section.rfind("profile ", 0) == 0) {
          sections.push_back(trim(std::string_view(section).substr(8)));
        }
      }
    }
    if (lineEnd >= text.size()) break;
    if (text[lineEnd] == '\r' && lineEnd + 1 < text.size() && text[lineEnd + 1] == '\n') position = lineEnd + 2;
    else position = lineEnd + 1;
  }
}

}  // namespace

std::vector<std::string> scanProfiles(const std::optional<std::string> &configContent,
                                      const std::optional<std::string> &credentialsContent) {
  std::vector<std::string> sections;
  appendSections(configContent, false, sections);
  appendSections(credentialsContent, true, sections);
  std::vector<std::string> out;
  out.reserve(sections.size());
  for (const auto &section : sections) {
    if (!section.empty()) out.push_back(section);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

form::StringField awsProfileField(const std::vector<std::string> &profiles) {
  form::StringField field;
  field.key = "profile";
  field.title = "AWS profile";
  if (profiles.empty()) {
    field.description = "No profiles found in your AWS configuration.";
  } else {
    field.description = "Found " + std::to_string(profiles.size()) + " profile" +
                        (profiles.size() == 1 ? "" : "s") + " in your AWS configuration.";
  }
  field.required = true;
  field.minLength = 1;
  field.pattern = "\\S";
  field.placeholder = "Profile name";
  field.custom = true;
  std::vector<form::Option> options;
  options.reserve(profiles.size());
  for (const auto &profile : profiles) {
    form::Option option;
    option.value = profile;
    option.label = profile;
    options.push_back(std::move(option));
  }
  field.options = std::move(options);
  return field;
}

bool isBedrockPackage(const std::string &package) {
  return package.rfind(std::string(nativePackagePrefix), 0) == 0;
}

TransformResult transform(const TransformInput &input, const EnvLookup &env) {
  TransformResult result;
  result.settings = mergeObjects(Json::object(), input.settings);
  result.activation = input.activation;
  if (!isBedrockPackage(input.package)) return result;

  const std::string &integrationID = input.integrationID ? *input.integrationID : input.id;
  if (integrationID == providerID) result.settings = mergeObjects(result.settings, input.loginSettings);

  bool chain = stringField(result.settings, "profile").has_value();
  if (!chain) {
    for (const std::string_view name : chainEnv) {
      if (truthy(env(std::string(name)))) {
        chain = true;
        break;
      }
    }
  }
  if (chain && result.activation == "auto") result.activation = "enabled";

  const auto regionEnv = env("AWS_REGION");
  const auto defaultRegionEnv = regionEnv ? regionEnv : env("AWS_DEFAULT_REGION");
  const std::string region = defaultRegionEnv ? *defaultRegionEnv : "us-east-1";
  if (!stringField(result.settings, "region").has_value()) result.settings["region"] = region;

  const auto baseURL = stringField(result.settings, "baseURL");
  const auto endpoint = stringField(result.settings, "endpoint");
  if (!baseURL.has_value() && endpoint.has_value()) result.settings["baseURL"] = *endpoint;
  result.settings.erase("endpoint");
  return result;
}

}  // namespace lazycode::schema::provider_amazon_bedrock
