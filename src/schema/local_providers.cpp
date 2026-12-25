#include "schema/local_providers.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "schema/provider.hpp"
#include "schema/provider_configured.hpp"
#include "util/url.hpp"

namespace lazycode::schema::local_providers {

namespace {

[[noreturn]] void fail(std::string path, std::string message) {
  throw DecodeFailure{DecodeError{{Issue{std::move(path), std::move(message)}}}};
}

void requireObject(const Json &value, const std::string &path) {
  if (!value.is_object()) fail(path, "expected object");
}

const Json *requiredField(const Json &object, std::string_view key, const std::string &prefix) {
  requireObject(object, prefix);
  const auto found = object.find(std::string(key));
  if (found == object.end()) fail(prefix + std::string(key), "missing required property");
  return &*found;
}

std::string requiredString(const Json &object, std::string_view key, const std::string &prefix = "") {
  const Json &value = *requiredField(object, key, prefix);
  if (!value.is_string()) fail(prefix + std::string(key), "expected string");
  return value.get<std::string>();
}

bool requiredBool(const Json &object, std::string_view key, const std::string &prefix = "") {
  const Json &value = *requiredField(object, key, prefix);
  if (!value.is_boolean()) fail(prefix + std::string(key), "expected boolean");
  return value.get<bool>();
}

int64_t requiredInt(const Json &object, std::string_view key, const std::string &prefix = "") {
  const Json &value = *requiredField(object, key, prefix);
  if (!detail::integral(value)) fail(prefix + std::string(key), "expected integer");
  return value.get<int64_t>();
}

std::optional<int64_t> requiredNullableInt(const Json &object, std::string_view key, const std::string &prefix = "") {
  const Json &value = *requiredField(object, key, prefix);
  if (value.is_null()) return std::nullopt;
  if (!detail::integral(value)) fail(prefix + std::string(key), "expected integer or null");
  return value.get<int64_t>();
}

std::optional<std::string> optionalString(const Json &object, std::string_view key, const std::string &prefix) {
  const auto found = object.find(std::string(key));
  if (found == object.end()) return std::nullopt;
  if (!found->is_string()) fail(prefix + std::string(key), "expected string");
  return found->get<std::string>();
}

std::optional<std::string> optionalNullableString(const Json &object, std::string_view key,
                                                  const std::string &prefix) {
  const auto found = object.find(std::string(key));
  if (found == object.end() || found->is_null()) return std::nullopt;
  if (!found->is_string()) fail(prefix + std::string(key), "expected string or null");
  return found->get<std::string>();
}

std::optional<bool> optionalBool(const Json &object, std::string_view key, const std::string &prefix) {
  const auto found = object.find(std::string(key));
  if (found == object.end()) return std::nullopt;
  if (!found->is_boolean()) fail(prefix + std::string(key), "expected boolean");
  return found->get<bool>();
}

std::string trimTrailingSlashes(std::string value) {
  size_t end = value.size();
  while (end > 0 && value[end - 1] == '/') --end;
  value.resize(end);
  return value;
}

std::string stripSuffix(const std::string &path, std::string_view pattern) {
  if (pattern.empty()) return path;
  const std::regex expression(std::string(pattern), std::regex::ECMAScript);
  std::smatch match;
  if (!std::regex_search(path, match, expression)) return path;
  const auto position = static_cast<size_t>(match.position());
  const auto length = static_cast<size_t>(match.length());
  return path.substr(0, position) + path.substr(position + length);
}

std::optional<std::string> stringSetting(const std::optional<provider::Settings> &settings,
                                         const std::string &key) {
  if (!settings) return std::nullopt;
  const auto found = settings->rest.find(key);
  if (found == settings->rest.end() || !found->second.is_string()) return std::nullopt;
  return found->second.get<std::string>();
}

OllamaDetails parseOllamaDetails(const Json &value, const std::string &path) {
  requireObject(value, path);
  const std::string prefix = path.empty() ? "" : path + ".";
  OllamaDetails details;
  details.parent_model = optionalString(value, "parent_model", prefix);
  details.format = requiredString(value, "format", prefix);
  details.family = requiredString(value, "family", prefix);
  if (const auto families = value.find("families"); families != value.end()) {
    if (!families->is_array()) fail(prefix + "families", "expected array");
    std::vector<std::string> list;
    for (size_t index = 0; index < families->size(); ++index) {
      const Json &entry = (*families)[index];
      if (!entry.is_string()) fail(prefix + "families." + std::to_string(index), "expected string");
      list.push_back(entry.get<std::string>());
    }
    details.families = std::move(list);
  }
  details.parameter_size = requiredString(value, "parameter_size", prefix);
  details.quantization_level = requiredString(value, "quantization_level", prefix);
  return details;
}

}  // namespace

ResolvedSource configured(const std::vector<config::Entry> &entries, const std::string &providerID,
                          const std::optional<std::string> &origin, std::string_view stripPathSuffixPattern) {
  const auto settings = provider_configured::foldSettings(entries, providerID);
  const auto configuredBase = stringSetting(settings, "baseURL");
  std::string rawBase;
  if (configuredBase) {
    rawBase = *configuredBase;
  } else if (origin) {
    rawBase = trimTrailingSlashes(*origin) + "/v1";
  }

  ResolvedSource out;
  out.baseURL = trimTrailingSlashes(rawBase);
  out.apiKey = stringSetting(settings, "apiKey");
  out.explicit_ = configuredBase.has_value();

  const auto parsed = util::Url::parse(out.baseURL);
  if (!parsed || (parsed->scheme() != "http" && parsed->scheme() != "https")) return out;

  const std::string path = trimTrailingSlashes(parsed->pathname());
  const std::string prefix = stripSuffix(path, stripPathSuffixPattern);
  out.root = parsed->origin() + prefix;
  return out;
}

std::vector<LmStudioRemoteModel> parseLmStudioModels(const Json &value) {
  requireObject(value, "");
  const Json &models = *requiredField(value, "models", "");
  if (!models.is_array()) fail("models", "expected array");

  std::vector<LmStudioRemoteModel> out;
  out.reserve(models.size());
  for (size_t index = 0; index < models.size(); ++index) {
    const std::string prefix = "models." + std::to_string(index) + ".";
    const Json &item = models[index];
    requireObject(item, prefix);
    LmStudioRemoteModel model;
    model.type = requiredString(item, "type", prefix);
    model.key = requiredString(item, "key", prefix);
    model.display_name = requiredString(item, "display_name", prefix);
    model.architecture = optionalNullableString(item, "architecture", prefix);

    const Json &instances = *requiredField(item, "loaded_instances", prefix);
    if (!instances.is_array()) fail(prefix + "loaded_instances", "expected array");
    for (size_t instance = 0; instance < instances.size(); ++instance) {
      const std::string instancePrefix = prefix + "loaded_instances." + std::to_string(instance) + ".";
      const Json &entry = instances[instance];
      requireObject(entry, instancePrefix);
      const Json &config = *requiredField(entry, "config", instancePrefix);
      requireObject(config, instancePrefix + "config");
      model.loaded_context_lengths.push_back(requiredInt(config, "context_length", instancePrefix + "config."));
    }

    model.max_context_length = requiredNullableInt(item, "max_context_length", prefix);

    const auto capabilities = item.find("capabilities");
    if (capabilities != item.end()) {
      if (!capabilities->is_object()) fail(prefix + "capabilities", "expected object");
      model.capabilities_vision = requiredBool(*capabilities, "vision", prefix + "capabilities.");
      model.capabilities_trained_for_tool_use =
          requiredBool(*capabilities, "trained_for_tool_use", prefix + "capabilities.");
    }
    model.has_vision_adapter = optionalBool(item, "has_vision_adapter", prefix);
    out.push_back(std::move(model));
  }

  std::vector<LmStudioRemoteModel> filtered;
  filtered.reserve(out.size());
  for (auto &model : out) {
    if ((model.type == "llm" || model.type == "decision") && !model.key.empty()) {
      filtered.push_back(std::move(model));
    }
  }
  std::stable_sort(filtered.begin(), filtered.end(),
                   [](const LmStudioRemoteModel &left, const LmStudioRemoteModel &right) {
                     return left.key < right.key;
                   });
  return filtered;
}

LocalModel lmStudioModel(const LmStudioRemoteModel &item) {
  LocalModel out;
  out.id = item.key;
  out.name = !item.display_name.empty() ? item.display_name : item.key;
  out.family = item.architecture;
  out.type = item.type == "decision" ? "decision" : "chat";
  out.tools = item.capabilities_trained_for_tool_use;
  out.vision = item.capabilities_vision.has_value() ? item.capabilities_vision : item.has_vision_adapter;
  if (!item.loaded_context_lengths.empty()) {
    out.context = *std::min_element(item.loaded_context_lengths.begin(), item.loaded_context_lengths.end());
  } else {
    out.context = item.max_context_length;
  }
  return out;
}

std::vector<VllmRemoteModel> parseVllmModels(const Json &value) {
  requireObject(value, "");
  const Json &data = *requiredField(value, "data", "");
  if (!data.is_array()) fail("data", "expected array");

  std::vector<VllmRemoteModel> out;
  out.reserve(data.size());
  for (size_t index = 0; index < data.size(); ++index) {
    const std::string prefix = "data." + std::to_string(index) + ".";
    const Json &item = data[index];
    requireObject(item, prefix);
    VllmRemoteModel model;
    model.id = requiredString(item, "id", prefix);
    model.owned_by = requiredString(item, "owned_by", prefix);
    model.max_model_len = requiredNullableInt(item, "max_model_len", prefix);
    out.push_back(std::move(model));
  }

  std::vector<VllmRemoteModel> filtered;
  filtered.reserve(out.size());
  for (auto &model : out) {
    if (model.owned_by == "vllm" && !model.id.empty()) filtered.push_back(std::move(model));
  }
  std::stable_sort(filtered.begin(), filtered.end(),
                   [](const VllmRemoteModel &left, const VllmRemoteModel &right) { return left.id < right.id; });
  return filtered;
}

LocalModel vllmModel(const VllmRemoteModel &item) {
  LocalModel out;
  out.id = item.id;
  out.context = item.max_model_len;
  return out;
}

std::vector<OllamaSummary> parseOllamaTags(const Json &value) {
  requireObject(value, "");
  const Json &models = *requiredField(value, "models", "");
  if (!models.is_array()) fail("models", "expected array");

  std::vector<OllamaSummary> out;
  out.reserve(models.size());
  for (size_t index = 0; index < models.size(); ++index) {
    const std::string prefix = "models." + std::to_string(index) + ".";
    const Json &item = models[index];
    requireObject(item, prefix);
    OllamaSummary summary;
    summary.name = requiredString(item, "name", prefix);
    summary.model = requiredString(item, "model", prefix);
    summary.remote_model = optionalString(item, "remote_model", prefix);
    summary.remote_host = optionalString(item, "remote_host", prefix);
    summary.modified_at = requiredString(item, "modified_at", prefix);
    summary.size = requiredInt(item, "size", prefix);
    summary.digest = requiredString(item, "digest", prefix);
    summary.details = parseOllamaDetails(*requiredField(item, "details", prefix), prefix + "details");
    out.push_back(std::move(summary));
  }

  std::vector<OllamaSummary> filtered;
  filtered.reserve(out.size());
  for (auto &summary : out) {
    if (!summary.model.empty()) filtered.push_back(std::move(summary));
  }
  std::stable_sort(filtered.begin(), filtered.end(),
                   [](const OllamaSummary &left, const OllamaSummary &right) { return left.model < right.model; });
  return filtered;
}

OllamaShow parseOllamaShow(const Json &value) {
  requireObject(value, "");
  OllamaShow out;
  out.parameters = optionalString(value, "parameters", "");
  out.license = optionalString(value, "license", "");
  out.modified_at = optionalString(value, "modified_at", "");
  if (const auto details = value.find("details"); details != value.end()) {
    out.details = parseOllamaDetails(*details, "details");
  }
  out.template_ = optionalString(value, "template", "");
  if (const auto capabilities = value.find("capabilities"); capabilities != value.end()) {
    if (!capabilities->is_array()) fail("capabilities", "expected array");
    std::vector<std::string> list;
    for (size_t index = 0; index < capabilities->size(); ++index) {
      const Json &entry = (*capabilities)[index];
      if (!entry.is_string()) fail("capabilities." + std::to_string(index), "expected string");
      list.push_back(entry.get<std::string>());
    }
    out.capabilities = std::move(list);
  }
  if (const auto info = value.find("model_info"); info != value.end()) {
    if (!info->is_object()) fail("model_info", "expected object");
    out.model_info = *info;
  }
  return out;
}

Json ollamaShowBody(const std::string &model) { return Json{{"model", model}}; }

LocalModel ollamaModel(const OllamaDiscovered &item) {
  LocalModel out;
  out.id = item.summary.model;
  out.name = !item.summary.name.empty() ? item.summary.name : item.summary.model;
  out.family = item.summary.details.family;
  if (item.show.details && !item.show.details->family.empty()) out.family = item.show.details->family;
  if (item.show.capabilities) {
    const auto has = [&](const std::string &capability) {
      return std::find(item.show.capabilities->begin(), item.show.capabilities->end(), capability) !=
             item.show.capabilities->end();
    };
    out.tools = has("tools");
    out.vision = has("vision");
  }
  if (item.show.model_info) {
    constexpr std::string_view suffix = ".context_length";
    for (const auto &[key, value] : item.show.model_info->items()) {
      if (key.size() < suffix.size() || key.compare(key.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
      if (!value.is_number()) continue;
      const double number = value.get<double>();
      if (std::isfinite(number) && number > 0) {
        out.context = static_cast<int64_t>(number);
        break;
      }
    }
  }
  return out;
}

}  // namespace lazycode::schema::local_providers
