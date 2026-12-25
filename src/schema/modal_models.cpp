#include "schema/modal_models.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <utility>

namespace lazycode::schema::modal_models {
namespace {

constexpr const char *packageName = "@opencode/ai/providers/openai-compatible";

[[noreturn]] void fail(std::string path, std::string message) {
  throw DecodeFailure{DecodeError{{Issue{std::move(path), std::move(message)}}}};
}

struct ModelDecodeError {};

[[noreturn]] void badModel() { throw ModelDecodeError{}; }

const Json *member(const Json &object, const char *key) {
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

std::optional<std::string> optionalString(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (!value) return std::nullopt;
  if (!value->is_string()) badModel();
  return value->get<std::string>();
}

std::vector<std::string> decodeStringArray(const Json &value) {
  if (!value.is_array()) badModel();
  std::vector<std::string> out;
  out.reserve(value.size());
  for (const auto &entry : value) {
    if (!entry.is_string()) badModel();
    out.push_back(entry.get<std::string>());
  }
  return out;
}

std::optional<std::vector<std::string>> optionalStringArray(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (!value) return std::nullopt;
  return decodeStringArray(*value);
}

std::optional<double> optionalNumber(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (!value) return std::nullopt;
  if (!value->is_number()) badModel();
  return value->get<double>();
}

std::optional<Price> optionalPrice(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (!value) return std::nullopt;
  if (value->is_string()) return Price{value->get<std::string>()};
  if (value->is_number()) return Price{value->get<double>()};
  badModel();
}

std::optional<Pricing> optionalPricing(const Json &object) {
  const Json *value = member(object, "pricing");
  if (!value) return std::nullopt;
  if (!value->is_object()) badModel();
  Pricing pricing;
  pricing.prompt = optionalPrice(*value, "prompt");
  pricing.completion = optionalPrice(*value, "completion");
  pricing.input_cache_read = optionalPrice(*value, "input_cache_read");
  return pricing;
}

std::optional<std::vector<ReasoningOption>> optionalReasoningOptions(const Json &object) {
  const Json *value = member(object, "reasoning_options");
  if (!value) return std::nullopt;
  if (!value->is_array()) badModel();
  std::vector<ReasoningOption> out;
  out.reserve(value->size());
  for (const auto &entry : *value) {
    if (!entry.is_object()) badModel();
    const Json *type = member(entry, "type");
    if (!type || !type->is_string() || type->get<std::string>() != "effort") badModel();
    const Json *values = member(entry, "values");
    if (!values || !values->is_array()) badModel();
    ReasoningOption option;
    option.type = "effort";
    option.values.reserve(values->size());
    for (const auto &item : *values) {
      if (item.is_null()) {
        option.values.push_back(std::nullopt);
      } else if (item.is_string()) {
        option.values.push_back(item.get<std::string>());
      } else {
        badModel();
      }
    }
    out.push_back(std::move(option));
  }
  return out;
}

std::optional<Interleaved> optionalInterleaved(const Json &object) {
  const Json *value = member(object, "interleaved");
  if (!value) return std::nullopt;
  if (value->is_boolean()) return Interleaved{std::in_place_type<bool>, value->get<bool>()};
  if (value->is_object()) {
    const Json *field = member(*value, "field");
    if (!field || !field->is_string()) badModel();
    const std::string name = field->get<std::string>();
    if (name != "reasoning" && name != "reasoning_content" && name != "reasoning_details") badModel();
    return Interleaved{std::in_place_type<std::string>, name};
  }
  badModel();
}

std::string trimTrailingSlashes(std::string value) {
  std::size_t end = value.size();
  while (end > 0 && value[end - 1] == '/') --end;
  value.resize(end);
  return value;
}

// Number(string) for the decimal/radix spellings that reach price parsing.
double jsNumber(const std::string &text) {
  auto isSpace = [](unsigned char character) {
    return character == ' ' || character == '\t' || character == '\n' || character == '\r' ||
           character == '\f' || character == '\v';
  };
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && isSpace(static_cast<unsigned char>(text[begin]))) ++begin;
  while (end > begin && isSpace(static_cast<unsigned char>(text[end - 1]))) --end;
  if (begin == end) return 0.0;
  const std::string trimmed = text.substr(begin, end - begin);
  const double infinity = std::numeric_limits<double>::infinity();
  if (trimmed == "Infinity" || trimmed == "+Infinity") return infinity;
  if (trimmed == "-Infinity") return -infinity;

  auto parseRadix = [&trimmed](int base, std::size_t prefix) -> double {
    if (trimmed.size() <= prefix) return std::numeric_limits<double>::quiet_NaN();
    double value = 0;
    for (std::size_t index = prefix; index < trimmed.size(); ++index) {
      const char character = trimmed[index];
      int digit = -1;
      if (character >= '0' && character <= '9') digit = character - '0';
      else if (character >= 'a' && character <= 'f') digit = character - 'a' + 10;
      else if (character >= 'A' && character <= 'F') digit = character - 'A' + 10;
      if (digit < 0 || digit >= base) return std::numeric_limits<double>::quiet_NaN();
      value = value * base + digit;
    }
    return value;
  };
  if (trimmed.size() > 2 && trimmed[0] == '0') {
    const char prefix = trimmed[1];
    if (prefix == 'x' || prefix == 'X') return parseRadix(16, 2);
    if (prefix == 'b' || prefix == 'B') return parseRadix(2, 2);
    if (prefix == 'o' || prefix == 'O') return parseRadix(8, 2);
  }
  if (trimmed.find_first_of("xXpP") != std::string::npos) return std::numeric_limits<double>::quiet_NaN();
  char *parseEnd = nullptr;
  const double parsed = std::strtod(trimmed.c_str(), &parseEnd);
  if (parseEnd != trimmed.c_str() + trimmed.size()) return std::numeric_limits<double>::quiet_NaN();
  return parsed;
}

double priceNumber(const Price &value) {
  if (std::holds_alternative<double>(value)) return std::get<double>(value);
  return jsNumber(std::get<std::string>(value));
}

money::USDPerMillionTokens price(const std::optional<Price> &value, money::USDPerMillionTokens fallback) {
  if (!value) return fallback;
  const double parsed = priceNumber(*value) * 1'000'000.0;
  return std::isfinite(parsed) ? parsed : fallback;
}

int64_t limit(std::optional<double> value, int64_t fallback) {
  if (!value) return fallback;
  const double truncated = std::trunc(*value);
  if (!std::isfinite(truncated) || truncated < 0 ||
      truncated > static_cast<double>(std::numeric_limits<int64_t>::max())) {
    return fallback;
  }
  return static_cast<int64_t>(truncated);
}

std::optional<model::Settings> mergeSettings(const std::optional<model::Settings> &base, const std::string &baseURL) {
  model::Settings settings = base.value_or(model::Settings{});
  // Provider.mergeOverlay(base, { baseURL, provider }) deep-merges objects, but
  // the overlay has only two string entries, which replace either kind of base.
  settings.rest["baseURL"] = baseURL;
  settings.rest["provider"] = std::string(PROVIDER_ID);
  return settings;
}

std::optional<model_compatibility::Compatibility> compatibilityOf(const RemoteModel &remote,
                                                                 const model::Info *previous) {
  if (remote.interleaved && std::holds_alternative<std::string>(*remote.interleaved)) {
    model_compatibility::Compatibility compatibility;
    compatibility.reasoningField = std::get<std::string>(*remote.interleaved);
    return compatibility;
  }
  if (previous) return previous->compatibility;
  return std::nullopt;
}

std::vector<model::Variant> variantsOf(const RemoteModel &remote) {
  std::vector<model::Variant> out;
  std::vector<std::string> seen;
  if (!remote.reasoning_options) return out;
  for (const auto &option : *remote.reasoning_options) {
    for (const auto &value : option.values) {
      const std::string effort = value.value_or("none");
      if (std::find(seen.begin(), seen.end(), effort) != seen.end()) continue;
      seen.push_back(effort);
      model::Variant variant;
      variant.id = effort;
      model::VariantSettings settings;
      settings.rest["reasoningEffort"] = effort;
      variant.settings = std::move(settings);
      out.push_back(std::move(variant));
    }
  }
  return out;
}

model::Info build(const std::string &baseURL, const RemoteModel &remote, const model::Info *previous) {
  const model::Cost *previousCost = previous && !previous->cost.empty() ? &previous->cost.front() : nullptr;
  const auto previousInput = previous ? previous->limit.input : std::nullopt;

  model::Info out = model::defaultInfo(PROVIDER_ID, remote.id);
  out.id = remote.id;
  out.modelID = remote.id;
  out.providerID = std::string(PROVIDER_ID);
  out.name = remote.name ? *remote.name : (previous ? previous->name : remote.id);
  out.family = previous ? previous->family : std::nullopt;
  out.compatibility = compatibilityOf(remote, previous);
  out.package = std::string(packageName);
  out.settings = mergeSettings(previous ? previous->settings : std::nullopt, baseURL);
  out.headers = previous ? previous->headers : std::nullopt;
  out.body = previous ? previous->body : std::nullopt;

  model::Capabilities capabilities;
  if (remote.supported_features) {
    capabilities.tools =
        std::find(remote.supported_features->begin(), remote.supported_features->end(), "tools") !=
        remote.supported_features->end();
  } else if (previous) {
    capabilities.tools = previous->capabilities.tools;
  } else {
    capabilities.tools = true;
  }
  capabilities.input = remote.input_modalities
                           ? *remote.input_modalities
                           : (previous ? previous->capabilities.input : std::vector<std::string>{"text"});
  capabilities.output = remote.output_modalities
                            ? *remote.output_modalities
                            : (previous ? previous->capabilities.output : std::vector<std::string>{"text"});
  capabilities.freeform = std::nullopt;
  capabilities.temperature = std::nullopt;
  out.capabilities = std::move(capabilities);

  out.variants = remote.reasoning_options ? variantsOf(remote) : (previous ? previous->variants : std::vector<model::Variant>{});
  out.time = previous ? previous->time : model::Info::Time{0};

  model::Cost cost;
  cost.input = price(remote.pricing ? remote.pricing->prompt : std::nullopt,
                     previousCost ? previousCost->input : 0.0);
  cost.output = price(remote.pricing ? remote.pricing->completion : std::nullopt,
                      previousCost ? previousCost->output : 0.0);
  cost.cache.read = price(remote.pricing ? remote.pricing->input_cache_read : std::nullopt,
                          previousCost ? previousCost->cache.read : 0.0);
  cost.cache.write = previousCost ? previousCost->cache.write : 0.0;
  out.cost = {std::move(cost)};

  out.status = previous ? previous->status : "active";
  out.enabled = previous ? previous->enabled : true;
  out.limit.context = limit(remote.context_length, previous ? previous->limit.context : 0);
  out.limit.input = previousInput;
  out.limit.output = limit(remote.max_output_length, previous ? previous->limit.output : 0);
  return out;
}

}  // namespace

std::optional<RemoteModel> decodeModel(const Json &raw) {
  try {
    if (!raw.is_object()) return std::nullopt;
    const Json *id = member(raw, "id");
    if (!id || !id->is_string()) return std::nullopt;
    RemoteModel out;
    out.id = id->get<std::string>();
    out.base_model_id = optionalString(raw, "base_model_id");
    out.hugging_face_id = optionalString(raw, "hugging_face_id");
    out.name = optionalString(raw, "name");
    out.input_modalities = optionalStringArray(raw, "input_modalities");
    out.output_modalities = optionalStringArray(raw, "output_modalities");
    out.context_length = optionalNumber(raw, "context_length");
    out.max_output_length = optionalNumber(raw, "max_output_length");
    out.pricing = optionalPricing(raw);
    out.supported_sampling_parameters = optionalStringArray(raw, "supported_sampling_parameters");
    out.supported_features = optionalStringArray(raw, "supported_features");
    out.reasoning_options = optionalReasoningOptions(raw);
    out.interleaved = optionalInterleaved(raw);
    return out;
  } catch (const ModelDecodeError &) {
    return std::nullopt;
  }
}

Snapshot decodeSnapshot(const Json &body) {
  if (!body.is_object()) fail("", "expected object");
  const Json *data = member(body, "data");
  if (!data) fail("data", "missing required property");
  if (!data->is_array()) fail("data", "expected array");
  Snapshot out;
  out.reserve(data->size());
  for (const auto &raw : *data) {
    if (auto model = decodeModel(raw)) out.push_back(std::move(*model));
  }
  return out;
}

std::map<model::ID, model::Info> derive(const std::string &baseURL, const Snapshot &remote,
                                        const std::vector<model::Info> &existing) {
  std::map<model::ID, const model::Info *> templates;
  for (const auto &model : existing) templates[model.id] = &model;
  std::map<model::ID, model::Info> result;
  for (const auto &item : remote) {
    const std::string key = item.base_model_id ? *item.base_model_id
                                               : (item.hugging_face_id ? *item.hugging_face_id : item.id);
    const model::Info *previous = nullptr;
    if (const auto found = templates.find(key); found != templates.end()) previous = found->second;
    result.insert_or_assign(item.id, build(baseURL, item, previous));
  }
  return result;
}

asio::awaitable<Result<Snapshot, std::string>> load(platform::HttpClient http, std::string baseURL,
                                                    std::string apiKey) {
  platform::HttpRequest request;
  request.method = "GET";
  request.url = trimTrailingSlashes(std::move(baseURL)) + "/models";
  request.headers["Authorization"] = "Bearer " + apiKey;
  platform::HttpOptions options;
  options.timeout = std::chrono::milliseconds(3000);
  auto response = co_await http.execute(std::move(request), std::move(options));
  if (!response) co_return Result<Snapshot, std::string>::err(std::move(response).error());
  if (response->status < 200 || response->status >= 300) {
    co_return Result<Snapshot, std::string>::err("Modal models request failed with status " +
                                                 std::to_string(response->status));
  }
  const Json body = Json::parse(response->body, nullptr, false);
  if (body.is_discarded()) {
    co_return Result<Snapshot, std::string>::err("Modal models response is not valid JSON");
  }
  try {
    co_return Result<Snapshot, std::string>::ok(decodeSnapshot(body));
  } catch (const DecodeFailure &failure) {
    co_return Result<Snapshot, std::string>::err(failure.error.message());
  }
}

asio::awaitable<Result<std::map<model::ID, model::Info>, std::string>> get(
    platform::HttpClient http, std::string baseURL, std::string apiKey, std::vector<model::Info> existing) {
  auto loaded = co_await load(std::move(http), baseURL, apiKey);
  if (!loaded) {
    co_return Result<std::map<model::ID, model::Info>, std::string>::err(std::move(loaded).error());
  }
  co_return Result<std::map<model::ID, model::Info>, std::string>::ok(derive(baseURL, loaded.value(), existing));
}

}  // namespace lazycode::schema::modal_models
