#include "schema/v1/config_provider.hpp"

namespace lazycode::schema::config_provider_v1 {

std::string_view toString(ModelStatus value) {
  switch (value) {
    case ModelStatus::alpha: return "alpha";
    case ModelStatus::beta: return "beta";
    case ModelStatus::deprecated: return "deprecated";
    case ModelStatus::active: return "active";
  }
  return "active";
}

std::optional<ModelStatus> modelStatusFromString(std::string_view value) {
  if (value == "alpha") return ModelStatus::alpha;
  if (value == "beta") return ModelStatus::beta;
  if (value == "deprecated") return ModelStatus::deprecated;
  if (value == "active") return ModelStatus::active;
  return std::nullopt;
}

std::string_view toString(Modality value) {
  switch (value) {
    case Modality::text: return "text";
    case Modality::audio: return "audio";
    case Modality::image: return "image";
    case Modality::video: return "video";
    case Modality::pdf: return "pdf";
  }
  return "text";
}

std::optional<Modality> modalityFromString(std::string_view value) {
  if (value == "text") return Modality::text;
  if (value == "audio") return Modality::audio;
  if (value == "image") return Modality::image;
  if (value == "video") return Modality::video;
  if (value == "pdf") return Modality::pdf;
  return std::nullopt;
}

}  // namespace lazycode::schema::config_provider_v1

namespace lazycode::schema {
namespace cpv1 = config_provider_v1;

cpv1::ModelStatus Codec<cpv1::ModelStatus>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = cpv1::modelStatusFromString(text);
  if (!parsed) detail::mismatch("a model status", value);
  return *parsed;
}

Json Codec<cpv1::ModelStatus>::encode(cpv1::ModelStatus value) { return std::string(cpv1::toString(value)); }

cpv1::Modality Codec<cpv1::Modality>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = cpv1::modalityFromString(text);
  if (!parsed) detail::mismatch("a modality", value);
  return *parsed;
}

Json Codec<cpv1::Modality>::encode(cpv1::Modality value) { return std::string(cpv1::toString(value)); }

cpv1::Interleaved Codec<cpv1::Interleaved>::decode(const Json &value) {
  if (value.is_boolean()) return value.get<bool>();
  if (value.is_string()) return value.get<std::string>();
  ObjectDecoder fields(value);
  cpv1::InterleavedField out;
  out.field = fields.required<std::string>("field");
  return out;
}

Json Codec<cpv1::Interleaved>::encode(const cpv1::Interleaved &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) {
          return item;
        } else if constexpr (std::is_same_v<T, std::string>) {
          return item;
        } else {
          return Json{{"field", item.field}};
        }
      },
      value);
}

cpv1::Over200k Codec<cpv1::Over200k>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Over200k out;
  out.input = fields.required<double>("input");
  out.output = fields.required<double>("output");
  out.cache_read = fields.optional<double>("cache_read");
  out.cache_write = fields.optional<double>("cache_write");
  return out;
}

Json Codec<cpv1::Over200k>::encode(const cpv1::Over200k &value) {
  Json out = Json::object();
  out["input"] = value.input;
  out["output"] = value.output;
  put(out, "cache_read", value.cache_read);
  put(out, "cache_write", value.cache_write);
  return out;
}

cpv1::Cost Codec<cpv1::Cost>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Cost out;
  out.input = fields.required<double>("input");
  out.output = fields.required<double>("output");
  out.cache_read = fields.optional<double>("cache_read");
  out.cache_write = fields.optional<double>("cache_write");
  out.context_over_200k = fields.optional<cpv1::Over200k>("context_over_200k");
  return out;
}

Json Codec<cpv1::Cost>::encode(const cpv1::Cost &value) {
  Json out = Json::object();
  out["input"] = value.input;
  out["output"] = value.output;
  put(out, "cache_read", value.cache_read);
  put(out, "cache_write", value.cache_write);
  put(out, "context_over_200k", value.context_over_200k);
  return out;
}

cpv1::Limit Codec<cpv1::Limit>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Limit out;
  out.context = fields.optional<double>("context");
  out.input = fields.optional<double>("input");
  out.output = fields.optional<double>("output");
  return out;
}

Json Codec<cpv1::Limit>::encode(const cpv1::Limit &value) {
  Json out = Json::object();
  put(out, "context", value.context);
  put(out, "input", value.input);
  put(out, "output", value.output);
  return out;
}

cpv1::Modalities Codec<cpv1::Modalities>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Modalities out;
  out.input = fields.optional<std::vector<cpv1::Modality>>("input");
  out.output = fields.optional<std::vector<cpv1::Modality>>("output");
  return out;
}

Json Codec<cpv1::Modalities>::encode(const cpv1::Modalities &value) {
  Json out = Json::object();
  put(out, "input", value.input);
  put(out, "output", value.output);
  return out;
}

cpv1::Provider Codec<cpv1::Provider>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Provider out;
  out.npm = fields.optional<std::string>("npm");
  out.api = fields.optional<std::string>("api");
  return out;
}

Json Codec<cpv1::Provider>::encode(const cpv1::Provider &value) {
  Json out = Json::object();
  put(out, "npm", value.npm);
  put(out, "api", value.api);
  return out;
}

cpv1::Variant Codec<cpv1::Variant>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Variant out;
  out.disabled = fields.optional<bool>("disabled");
  if (value.is_object()) {
    for (const auto &[key, item] : value.items()) {
      if (key == "disabled") continue;
      out.rest.emplace(key, item);
    }
  }
  return out;
}

Json Codec<cpv1::Variant>::encode(const cpv1::Variant &value) {
  Json out = Json::object();
  put(out, "disabled", value.disabled);
  for (const auto &[key, item] : value.rest) out[key] = item;
  return out;
}

cpv1::Model Codec<cpv1::Model>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Model out;
  out.id = fields.optional<std::string>("id");
  out.name = fields.optional<std::string>("name");
  out.family = fields.optional<std::string>("family");
  out.release_date = fields.optional<std::string>("release_date");
  out.attachment = fields.optional<bool>("attachment");
  out.reasoning = fields.optional<bool>("reasoning");
  out.temperature = fields.optional<bool>("temperature");
  out.tool_call = fields.optional<bool>("tool_call");
  out.interleaved = fields.optional<cpv1::Interleaved>("interleaved");
  out.cost = fields.optional<cpv1::Cost>("cost");
  out.limit = fields.optional<cpv1::Limit>("limit");
  out.modalities = fields.optional<cpv1::Modalities>("modalities");
  out.experimental = fields.optional<bool>("experimental");
  out.status = fields.optional<cpv1::ModelStatus>("status");
  out.provider = fields.optional<cpv1::Provider>("provider");
  out.options = fields.optional<std::map<std::string, Json>>("options");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.variants = fields.optional<std::map<std::string, cpv1::Variant>>("variants");
  return out;
}

Json Codec<cpv1::Model>::encode(const cpv1::Model &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "name", value.name);
  put(out, "family", value.family);
  put(out, "release_date", value.release_date);
  put(out, "attachment", value.attachment);
  put(out, "reasoning", value.reasoning);
  put(out, "temperature", value.temperature);
  put(out, "tool_call", value.tool_call);
  put(out, "interleaved", value.interleaved);
  put(out, "cost", value.cost);
  put(out, "limit", value.limit);
  put(out, "modalities", value.modalities);
  put(out, "experimental", value.experimental);
  put(out, "status", value.status);
  put(out, "provider", value.provider);
  put(out, "options", value.options);
  put(out, "headers", value.headers);
  put(out, "variants", value.variants);
  return out;
}

cpv1::TimeoutOption Codec<cpv1::TimeoutOption>::decode(const Json &value) {
  if (value.is_boolean()) {
    if (!value.get<bool>()) return cpv1::TimeoutOption(false);
    detail::mismatch("false or a positive integer", value);
  }
  const int64_t number = Codec<int64_t>::decode(value);
  if (number <= 0) detail::mismatch("a positive integer", value);
  return cpv1::TimeoutOption(number);
}

Json Codec<cpv1::TimeoutOption>::encode(const cpv1::TimeoutOption &value) {
  if (const auto *flag = std::get_if<bool>(&value)) return *flag;
  return std::get<int64_t>(value);
}

cpv1::Options Codec<cpv1::Options>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Options out;
  out.apiKey = fields.optional<std::string>("apiKey");
  out.baseURL = fields.optional<std::string>("baseURL");
  out.enterpriseUrl = fields.optional<std::string>("enterpriseUrl");
  out.setCacheKey = fields.optional<bool>("setCacheKey");
  out.timeout = fields.optional<cpv1::TimeoutOption>("timeout");
  out.headerTimeout = fields.optional<cpv1::TimeoutOption>("headerTimeout");
  out.chunkTimeout = fields.optional<int64_t>("chunkTimeout");
  if (out.chunkTimeout && *out.chunkTimeout <= 0) fields.fail("chunkTimeout", "expected a positive integer");
  if (value.is_object()) {
    for (const auto &[key, item] : value.items()) {
      if (key == "apiKey" || key == "baseURL" || key == "enterpriseUrl" || key == "setCacheKey" ||
          key == "timeout" || key == "headerTimeout" || key == "chunkTimeout")
        continue;
      out.rest.emplace(key, item);
    }
  }
  return out;
}

Json Codec<cpv1::Options>::encode(const cpv1::Options &value) {
  Json out = Json::object();
  put(out, "apiKey", value.apiKey);
  put(out, "baseURL", value.baseURL);
  put(out, "enterpriseUrl", value.enterpriseUrl);
  put(out, "setCacheKey", value.setCacheKey);
  put(out, "timeout", value.timeout);
  put(out, "headerTimeout", value.headerTimeout);
  put(out, "chunkTimeout", value.chunkTimeout);
  for (const auto &[key, item] : value.rest) out[key] = item;
  return out;
}

cpv1::Info Codec<cpv1::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cpv1::Info out;
  out.api = fields.optional<std::string>("api");
  out.name = fields.optional<std::string>("name");
  out.env = fields.optional<std::vector<std::string>>("env");
  out.id = fields.optional<std::string>("id");
  out.npm = fields.optional<std::string>("npm");
  out.whitelist = fields.optional<std::vector<std::string>>("whitelist");
  out.blacklist = fields.optional<std::vector<std::string>>("blacklist");
  out.options = fields.optional<cpv1::Options>("options");
  out.models = fields.optional<std::map<std::string, cpv1::Model>>("models");
  return out;
}

Json Codec<cpv1::Info>::encode(const cpv1::Info &value) {
  Json out = Json::object();
  put(out, "api", value.api);
  put(out, "name", value.name);
  put(out, "env", value.env);
  put(out, "id", value.id);
  put(out, "npm", value.npm);
  put(out, "whitelist", value.whitelist);
  put(out, "blacklist", value.blacklist);
  put(out, "options", value.options);
  put(out, "models", value.models);
  return out;
}

}  // namespace lazycode::schema
