#include "schema/models_dev_v1.hpp"

#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lazycode::schema::models_dev::v1 {

namespace {

const Json *own(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

bool finite(const Json &value) {
  return value.is_number() && std::isfinite(value.get<double>());
}

bool optionalString(const Json &object, const char *key) {
  const auto *value = own(object, key);
  return value == nullptr || value->is_string();
}

bool optionalBoolean(const Json &object, const char *key) {
  const auto *value = own(object, key);
  return value == nullptr || value->is_boolean();
}

bool isStringRecord(const Json &value) {
  if (!value.is_object()) return false;
  for (const auto &entry : value.items()) {
    if (!entry.value().is_string()) return false;
  }
  return true;
}

bool isFiniteRecord(const Json &value) {
  if (!value.is_object()) return false;
  for (const auto &entry : value.items()) {
    if (!finite(entry.value())) return false;
  }
  return true;
}

struct CostTier {
  Json size;
  std::optional<Json> input;
  std::optional<Json> output;
  std::optional<Json> cacheRead;
  std::optional<Json> cacheWrite;
};

struct Cost {
  std::optional<Json> input;
  std::optional<Json> output;
  std::optional<Json> cacheRead;
  std::optional<Json> cacheWrite;
  std::vector<CostTier> tiers;
};

bool numberField(const Json &object, const char *key, std::optional<Json> &out) {
  const auto *value = own(object, key);
  if (value == nullptr) return true;
  if (!finite(*value)) return false;
  out = *value;
  return true;
}

bool decodeCost(const Json &value, Cost &out) {
  if (!value.is_object()) return false;
  if (!numberField(value, "input", out.input) || !numberField(value, "output", out.output) ||
      !numberField(value, "cache_read", out.cacheRead) || !numberField(value, "cache_write", out.cacheWrite)) {
    return false;
  }
  const auto *tiers = own(value, "tiers");
  if (tiers == nullptr) return true;
  if (!tiers->is_array()) return false;
  for (const auto &item : *tiers) {
    if (!item.is_object()) return false;
    const auto *tier = own(item, "tier");
    if (tier == nullptr || !tier->is_object()) return false;
    const auto *size = own(*tier, "size");
    if (size == nullptr || !finite(*size)) return false;
    CostTier decoded;
    decoded.size = *size;
    if (!numberField(item, "input", decoded.input) || !numberField(item, "output", decoded.output) ||
        !numberField(item, "cache_read", decoded.cacheRead) ||
        !numberField(item, "cache_write", decoded.cacheWrite)) {
      return false;
    }
    out.tiers.push_back(std::move(decoded));
  }
  return true;
}

struct ReasoningOption {
  std::string type;
  std::optional<std::vector<std::optional<std::string>>> values;
  std::optional<Json> min;
  std::optional<Json> max;
};

bool decodeReasoningOptions(const Json &value, std::vector<ReasoningOption> &out) {
  if (!value.is_array()) return false;
  for (const auto &item : value) {
    if (!item.is_object()) return false;
    const auto *type = own(item, "type");
    if (type == nullptr || !type->is_string()) return false;
    ReasoningOption option;
    option.type = type->get<std::string>();
    if (const auto *values = own(item, "values")) {
      if (!values->is_array()) return false;
      std::vector<std::optional<std::string>> decoded;
      for (const auto &entry : *values) {
        if (entry.is_null()) {
          decoded.push_back(std::nullopt);
        } else if (entry.is_string()) {
          decoded.push_back(entry.get<std::string>());
        } else {
          return false;
        }
      }
      option.values = std::move(decoded);
    }
    if (!numberField(item, "min", option.min) || !numberField(item, "max", option.max)) return false;
    out.push_back(std::move(option));
  }
  return true;
}

struct Modalities {
  std::vector<std::string> input;
  std::vector<std::string> output;
};

bool stringArray(const Json *value, std::vector<std::string> &out) {
  if (value == nullptr || !value->is_array()) return false;
  for (const auto &item : *value) {
    if (!item.is_string()) return false;
    out.push_back(item.get<std::string>());
  }
  return true;
}

bool decodeModalities(const Json &value, Modalities &out) {
  if (!value.is_object()) return false;
  return stringArray(own(value, "input"), out.input) && stringArray(own(value, "output"), out.output);
}

struct ExperimentalMode {
  std::optional<Cost> cost;
  std::optional<Json> body;
  std::optional<Json> headers;
};

struct Experimental {
  std::optional<std::map<std::string, ExperimentalMode>> modes;
};

bool decodeExperimentalMode(const Json &value, ExperimentalMode &out) {
  if (!value.is_object()) return false;
  if (const auto *costValue = own(value, "cost")) {
    Cost cost;
    if (!decodeCost(*costValue, cost)) return false;
    out.cost = std::move(cost);
  }
  if (const auto *provider = own(value, "provider")) {
    if (!provider->is_object()) return false;
    if (const auto *body = own(*provider, "body")) {
      if (!body->is_object()) return false;
      out.body = *body;
    }
    if (const auto *headers = own(*provider, "headers")) {
      if (!isStringRecord(*headers)) return false;
      out.headers = *headers;
    }
  }
  return true;
}

bool decodeExperimental(const Json &value, Experimental &out) {
  if (!value.is_object()) return false;
  const auto *modes = own(value, "modes");
  if (modes == nullptr) return true;
  if (!modes->is_object()) return false;
  std::map<std::string, ExperimentalMode> decoded;
  for (const auto &entry : modes->items()) {
    ExperimentalMode mode;
    if (!decodeExperimentalMode(entry.value(), mode)) return false;
    decoded.emplace(entry.key(), std::move(mode));
  }
  out.modes = std::move(decoded);
  return true;
}

struct ModelProvider {
  std::optional<std::string> npm;
  std::optional<std::string> api;
  std::optional<std::string> shape;
};

bool optionalStringValue(const Json &object, const char *key, std::optional<std::string> &out) {
  const auto *value = own(object, key);
  if (value == nullptr) return true;
  if (!value->is_string()) return false;
  out = value->get<std::string>();
  return true;
}

bool decodeModelProvider(const Json &value, ModelProvider &out) {
  if (!value.is_object()) return false;
  return optionalStringValue(value, "npm", out.npm) && optionalStringValue(value, "api", out.api) &&
         optionalStringValue(value, "shape", out.shape);
}

struct Interleaved {
  bool present = false;
  std::optional<bool> boolean;
  std::optional<std::string> text;
  std::optional<std::string> field;
};

bool decodeInterleaved(const Json &value, Interleaved &out) {
  out.present = true;
  if (value.is_boolean()) {
    out.boolean = value.get<bool>();
    return true;
  }
  if (value.is_string()) {
    out.text = value.get<std::string>();
    return true;
  }
  if (value.is_object()) {
    const auto *field = own(value, "field");
    if (field == nullptr || !field->is_string()) return false;
    out.field = field->get<std::string>();
    return true;
  }
  return false;
}

struct Model {
  std::string id;
  std::string name;
  std::string releaseDate;
  std::optional<std::string> type;
  std::optional<std::string> family;
  std::optional<std::string> status;
  std::optional<bool> reasoning;
  std::vector<ReasoningOption> reasoningOptions;
  std::optional<bool> temperature;
  std::optional<bool> toolCall;
  Interleaved interleaved;
  std::optional<Cost> cost;
  std::optional<Json> limit;
  std::optional<Modalities> modalities;
  std::optional<Experimental> experimental;
  std::optional<ModelProvider> provider;
};

bool decodeModel(const Json &value, Model &out) {
  if (!value.is_object()) return false;
  const auto *id = own(value, "id");
  const auto *name = own(value, "name");
  const auto *releaseDate = own(value, "release_date");
  if (id == nullptr || !id->is_string() || name == nullptr || !name->is_string() || releaseDate == nullptr ||
      !releaseDate->is_string()) {
    return false;
  }
  out.id = id->get<std::string>();
  out.name = name->get<std::string>();
  out.releaseDate = releaseDate->get<std::string>();
  if (!optionalString(value, "type") || !optionalString(value, "family") || !optionalString(value, "status") ||
      !optionalBoolean(value, "reasoning") || !optionalBoolean(value, "temperature") ||
      !optionalBoolean(value, "tool_call")) {
    return false;
  }
  if (const auto *type = own(value, "type")) out.type = type->get<std::string>();
  if (const auto *family = own(value, "family")) out.family = family->get<std::string>();
  if (const auto *status = own(value, "status")) out.status = status->get<std::string>();
  if (const auto *reasoning = own(value, "reasoning")) out.reasoning = reasoning->get<bool>();
  if (const auto *temperature = own(value, "temperature")) out.temperature = temperature->get<bool>();
  if (const auto *toolCall = own(value, "tool_call")) out.toolCall = toolCall->get<bool>();

  if (const auto *options = own(value, "reasoning_options")) {
    if (!decodeReasoningOptions(*options, out.reasoningOptions)) return false;
  }
  if (const auto *interleaved = own(value, "interleaved")) {
    if (!decodeInterleaved(*interleaved, out.interleaved)) return false;
  }
  if (const auto *cost = own(value, "cost")) {
    Cost decoded;
    if (!decodeCost(*cost, decoded)) return false;
    out.cost = std::move(decoded);
  }
  if (const auto *limit = own(value, "limit")) {
    if (!isFiniteRecord(*limit)) return false;
    out.limit = *limit;
  }
  if (const auto *modalities = own(value, "modalities")) {
    Modalities decoded;
    if (!decodeModalities(*modalities, decoded)) return false;
    out.modalities = std::move(decoded);
  }
  if (const auto *experimental = own(value, "experimental")) {
    Experimental decoded;
    if (!decodeExperimental(*experimental, decoded)) return false;
    out.experimental = std::move(decoded);
  }
  if (const auto *provider = own(value, "provider")) {
    ModelProvider decoded;
    if (!decodeModelProvider(*provider, decoded)) return false;
    out.provider = std::move(decoded);
  }
  return true;
}

struct Provider {
  std::string id;
  std::string name;
  std::vector<std::string> env;
  std::string npm;
  std::optional<std::string> api;
  std::map<std::string, Json> models;
};

bool decodeProvider(const Json &value, Provider &out) {
  if (!value.is_object()) return false;
  const auto *id = own(value, "id");
  const auto *name = own(value, "name");
  const auto *env = own(value, "env");
  const auto *npm = own(value, "npm");
  const auto *models = own(value, "models");
  if (id == nullptr || !id->is_string() || name == nullptr || !name->is_string() || npm == nullptr ||
      !npm->is_string() || models == nullptr || !models->is_object()) {
    return false;
  }
  if (!stringArray(env, out.env)) return false;
  if (!optionalString(value, "api")) return false;
  out.id = id->get<std::string>();
  out.name = name->get<std::string>();
  out.npm = npm->get<std::string>();
  if (const auto *api = own(value, "api")) out.api = api->get<std::string>();
  for (const auto &entry : models->items()) out.models.emplace(entry.key(), entry.value());
  return true;
}

Json cacheJson(const std::optional<Json> &read, const std::optional<Json> &write) {
  Json cache = Json::object();
  if (read) cache["read"] = *read;
  if (write) cache["write"] = *write;
  return cache;
}

Json convertCost(const Cost &input) {
  Json inputOverrides = Json::array();
  for (const auto &tier : input.tiers) {
    Json entry = Json::object();
    entry["when"] = Json{{"context", Json{{"gt", tier.size}}}};
    if (tier.input) entry["price"] = *tier.input;
    entry["cache"] = cacheJson(tier.cacheRead, tier.cacheWrite);
    inputOverrides.push_back(std::move(entry));
  }

  Json outputOverrides = Json::array();
  for (const auto &tier : input.tiers) {
    Json entry = Json::object();
    entry["when"] = Json{{"context", Json{{"gt", tier.size}}}};
    if (tier.output) entry["price"] = *tier.output;
    outputOverrides.push_back(std::move(entry));
  }

  Json text = Json::object();
  text["input"] = Json{
      {"price", input.input ? *input.input : Json(0)},
      {"cache", cacheJson(input.cacheRead, input.cacheWrite)},
      {"overrides", std::move(inputOverrides)},
  };
  text["output"] = Json{
      {"price", input.output ? *input.output : Json(0)},
      {"overrides", std::move(outputOverrides)},
  };
  return Json{{"text", std::move(text)}};
}

Json convertReasoning(const Model &model) {
  if (!model.reasoning.value_or(false)) return Json{{"supported", false}};
  Json out = Json::object();
  out["supported"] = true;
  for (const auto &option : model.reasoningOptions) {
    if (option.type == "toggle") {
      out["toggle"] = true;
      break;
    }
  }
  for (const auto &option : model.reasoningOptions) {
    if (option.type == "effort") {
      Json values = Json::array();
      if (option.values) {
        for (const auto &value : *option.values) {
          if (value && *value != "null") values.push_back(*value);
        }
      }
      out["effort"] = std::move(values);
      break;
    }
  }
  for (const auto &option : model.reasoningOptions) {
    if (option.type == "budget_tokens") {
      Json budget = Json::object();
      if (option.min) budget["min"] = *option.min;
      if (option.max) budget["max"] = *option.max;
      out["budget"] = std::move(budget);
      break;
    }
  }
  return out;
}

Json convertModel(const Model &model, const Provider &provider) {
  static const std::set<std::string> RESPONSES_BY_DEFAULT{
      "@ai-sdk/openai",
      "@ai-sdk/azure",
      "@ai-sdk/xai",
  };

  const std::string npm = model.provider && model.provider->npm ? *model.provider->npm : provider.npm;
  const std::optional<std::string> shape = model.provider ? model.provider->shape : std::nullopt;
  const bool responses = (shape && *shape == "responses") ||
                         (!shape && RESPONSES_BY_DEFAULT.contains(npm));
  const std::string protocol = responses ? "responses" : "chat-completions";

  std::optional<std::string> field;
  if (model.interleaved.text) {
    field = model.interleaved.text;
  } else if (model.interleaved.field) {
    field = model.interleaved.field;
  }

  Json modalities = Json::object();
  modalities["input"] = model.modalities ? Json(model.modalities->input) : Json::array({"text"});
  modalities["output"] = model.modalities ? Json(model.modalities->output) : Json::array({"text"});

  Json apiEntry = Json::object();
  apiEntry["base_url"] = model.provider && model.provider->api
                             ? *model.provider->api
                             : (provider.api ? *provider.api : std::string());
  apiEntry["sdk"] = Json{{"aisdk", npm}};
  if (field && !field->empty()) apiEntry["compatibility"] = Json{{"reasoning_field", *field}};

  Json out = Json::object();
  out["id"] = model.id;
  out["type"] = model.type ? *model.type : std::string("chat");
  out["name"] = model.name;
  if (model.family) out["family"] = *model.family;
  out["release_date"] = model.releaseDate;
  if (model.status) out["status"] = *model.status;
  out["modalities"] = std::move(modalities);

  Json capabilities = Json::object();
  capabilities["tools"] = Json{{"supported", model.toolCall.value_or(false)}};
  capabilities["reasoning"] = convertReasoning(model);
  if (model.temperature) capabilities["temperature"] = *model.temperature;
  out["capabilities"] = std::move(capabilities);

  if (model.limit) out["limit"] = *model.limit;
  if (model.cost) out["cost"] = convertCost(*model.cost);
  out["api"] = Json{{protocol, std::move(apiEntry)}};

  if (model.experimental && model.experimental->modes) {
    Json modes = Json::object();
    for (const auto &entry : *model.experimental->modes) {
      Json mode = Json::object();
      if (entry.second.cost) mode["cost"] = convertCost(*entry.second.cost);
      if (entry.second.body) mode["body"] = *entry.second.body;
      if (entry.second.headers) mode["headers"] = *entry.second.headers;
      modes[entry.first] = std::move(mode);
    }
    out["experimental"] = Json{{"modes", std::move(modes)}};
  }
  return out;
}

}  // namespace

bool isV1(const Json &catalog) {
  if (!catalog.is_object()) return false;
  for (const auto &entry : catalog.items()) {
    const auto *npm = own(entry.value(), "npm");
    if (npm != nullptr && npm->is_string()) return true;
  }
  return false;
}

Json toV2(const Json &catalog) {
  if (!catalog.is_object()) return catalog;
  Json out = Json::object();
  for (const auto &entry : catalog.items()) {
    const auto *npm = own(entry.value(), "npm");
    if (npm == nullptr || !npm->is_string()) {
      out[entry.key()] = entry.value();
      continue;
    }
    Provider provider;
    if (!decodeProvider(entry.value(), provider)) continue;
    Json models = Json::object();
    for (const auto &modelEntry : provider.models) {
      Model model;
      if (!decodeModel(modelEntry.second, model)) continue;
      models[modelEntry.first] = convertModel(model, provider);
    }
    Json converted = Json::object();
    converted["id"] = provider.id;
    converted["name"] = provider.name;
    converted["env"] = provider.env;
    converted["models"] = std::move(models);
    out[entry.key()] = std::move(converted);
  }
  return out;
}

}  // namespace lazycode::schema::models_dev::v1
