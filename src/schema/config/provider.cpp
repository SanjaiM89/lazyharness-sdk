#include "schema/config/provider.hpp"

#include <type_traits>

namespace lazycode::schema::config::provider {

std::string_view toString(DiscoveryFormat value) {
  switch (value) {
    case DiscoveryFormat::openai: return "openai";
    case DiscoveryFormat::openrouter: return "openrouter";
    case DiscoveryFormat::litellm: return "litellm";
  }
  return "openai";
}

}  // namespace lazycode::schema::config::provider

namespace lazycode::schema {
namespace cfg_provider = config::provider;

namespace {

bool isValidDiscoveryPath(const std::string &value) {
  if (value.size() < 2 || value[0] != '/') return false;
  if (value[1] == '/' || value[1] == '\\') return false;
  for (const char letter : value) {
    if (letter == '\\') return false;
  }
  for (size_t index = 1; index < value.size(); index++) {
    const char letter = value[index];
    if (letter == ' ' || letter == '\t' || letter == '\n' || letter == '\r') return false;
  }
  return true;
}

bool isValidReleaseDate(const std::string &value) {
  const auto digits = [&value](size_t start, size_t count) {
    if (start + count > value.size()) return false;
    for (size_t index = start; index < start + count; index++) {
      if (value[index] < '0' || value[index] > '9') return false;
    }
    return true;
  };
  return value.size() >= 7 && value.size() <= 10 && digits(0, 4) && value[4] == '-' && digits(5, 2) &&
         (value.size() == 7 || (value[7] == '-' && digits(8, 2)));
}

}  // namespace

cfg_provider::Request Codec<cfg_provider::Request>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::Request out;
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.body = fields.optional<std::map<std::string, Json>>("body");
  return out;
}

Json Codec<cfg_provider::Request>::encode(const cfg_provider::Request &value) {
  Json out = Json::object();
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  return out;
}

cfg_provider::Cache Codec<cfg_provider::Cache>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::Cache out;
  out.read = fields.optional<money::USDPerMillionTokens>("read");
  out.write = fields.optional<money::USDPerMillionTokens>("write");
  return out;
}

Json Codec<cfg_provider::Cache>::encode(const cfg_provider::Cache &value) {
  Json out = Json::object();
  put(out, "read", value.read);
  put(out, "write", value.write);
  return out;
}

cfg_provider::Cost Codec<cfg_provider::Cost>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::Cost out;
  if (fields.has("tier")) {
    const Json tier = fields.value().at("tier");
    ObjectDecoder tierFields(tier);
    if (tierFields.required<std::string>("type") != "context") tierFields.fail("type", "expected context");
    out.tier = cfg_provider::CostTier{.size = tierFields.required<int64_t>("size")};
  }
  out.input = fields.required<money::USDPerMillionTokens>("input");
  out.output = fields.required<money::USDPerMillionTokens>("output");
  out.cache = fields.optional<cfg_provider::Cache>("cache");
  return out;
}

Json Codec<cfg_provider::Cost>::encode(const cfg_provider::Cost &value) {
  Json out = Json::object();
  if (value.tier) out["tier"] = Json{{"type", "context"}, {"size", value.tier->size}};
  out["input"] = value.input;
  out["output"] = value.output;
  put(out, "cache", value.cache);
  return out;
}

cfg_provider::Limit Codec<cfg_provider::Limit>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::Limit out;
  out.context = fields.optional<int64_t>("context");
  out.input = fields.optional<int64_t>("input");
  out.output = fields.optional<int64_t>("output");
  return out;
}

Json Codec<cfg_provider::Limit>::encode(const cfg_provider::Limit &value) {
  Json out = Json::object();
  put(out, "context", value.context);
  put(out, "input", value.input);
  put(out, "output", value.output);
  return out;
}

cfg_provider::Reasoning Codec<cfg_provider::Reasoning>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const bool supported = fields.required<bool>("supported");
  if (!supported) return cfg_provider::ReasoningNotSupported{};
  cfg_provider::ReasoningSupported out;
  out.toggle = fields.optional<bool>("toggle");
  out.effort = fields.optional<std::vector<std::string>>("effort");
  if (fields.has("budget")) {
    const Json budget = fields.value().at("budget");
    ObjectDecoder budgetFields(budget);
    cfg_provider::ReasoningSupported::Budget parsed;
    parsed.min = budgetFields.optional<int64_t>("min");
    parsed.max = budgetFields.optional<int64_t>("max");
    out.budget = parsed;
  }
  return out;
}

Json Codec<cfg_provider::Reasoning>::encode(const cfg_provider::Reasoning &value) {
  return std::visit(
      [](const auto &reasoning) {
        using T = std::decay_t<decltype(reasoning)>;
        if constexpr (std::is_same_v<T, cfg_provider::ReasoningNotSupported>) {
          return Json{{"supported", false}};
        } else {
          Json out = Json::object();
          out["supported"] = true;
          put(out, "toggle", reasoning.toggle);
          put(out, "effort", reasoning.effort);
          if (reasoning.budget) {
            Json budget = Json::object();
            put(budget, "min", reasoning.budget->min);
            put(budget, "max", reasoning.budget->max);
            out["budget"] = std::move(budget);
          }
          return out;
        }
      },
      value);
}

cfg_provider::DiscoveryFormat Codec<cfg_provider::DiscoveryFormat>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "openai") return cfg_provider::DiscoveryFormat::openai;
  if (text == "openrouter") return cfg_provider::DiscoveryFormat::openrouter;
  if (text == "litellm") return cfg_provider::DiscoveryFormat::litellm;
  detail::mismatch("a discovery format", value);
}

Json Codec<cfg_provider::DiscoveryFormat>::encode(cfg_provider::DiscoveryFormat value) {
  return std::string(cfg_provider::toString(value));
}

cfg_provider::Discovery Codec<cfg_provider::Discovery>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::Discovery out;
  out.format = fields.required<cfg_provider::DiscoveryFormat>("format");
  out.path = fields.optional<std::string>("path");
  if (out.path && !isValidDiscoveryPath(*out.path)) fields.fail("path", "expected a URL path");
  return out;
}

Json Codec<cfg_provider::Discovery>::encode(const cfg_provider::Discovery &value) {
  Json out = Json::object();
  out["format"] = cfg_provider::toString(value.format);
  put(out, "path", value.path);
  return out;
}

cfg_provider::Capabilities Codec<cfg_provider::Capabilities>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::Capabilities out;
  out.tools = fields.optional<bool>("tools");
  out.freeform = fields.optional<std::vector<tool::FreeformFormat>>("freeform");
  out.input = fields.optional<std::vector<std::string>>("input");
  out.output = fields.optional<std::vector<std::string>>("output");
  out.temperature = fields.optional<bool>("temperature");
  out.reasoning = fields.optional<cfg_provider::Reasoning>("reasoning");
  return out;
}

Json Codec<cfg_provider::Capabilities>::encode(const cfg_provider::Capabilities &value) {
  Json out = Json::object();
  put(out, "tools", value.tools);
  put(out, "freeform", value.freeform);
  put(out, "input", value.input);
  put(out, "output", value.output);
  put(out, "temperature", value.temperature);
  put(out, "reasoning", value.reasoning);
  return out;
}

cfg_provider::VariantSettings Codec<cfg_provider::VariantSettings>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::VariantSettings out;
  if (fields.has("compaction")) out.compaction = fields.required<provider::Compaction>("compaction");
  if (fields.has("encoding")) out.encoding = fields.required<provider::Encoding>("encoding");
  for (const auto &[key, item] : fields.value().items()) {
    if (key == "compaction" || key == "encoding") continue;
    out.rest.emplace(key, item);
  }
  return out;
}

Json Codec<cfg_provider::VariantSettings>::encode(const cfg_provider::VariantSettings &value) {
  Json out = Json::object();
  if (value.compaction) out["compaction"] = encodeValue(*value.compaction);
  if (value.encoding) out["encoding"] = encodeValue(*value.encoding);
  for (const auto &[key, item] : value.rest) out[key] = item;
  return out;
}

cfg_provider::VariantConfig Codec<cfg_provider::VariantConfig>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::VariantConfig out;
  out.id = fields.required<std::string>("id");
  out.settings = fields.optional<cfg_provider::VariantSettings>("settings");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.body = fields.optional<std::map<std::string, Json>>("body");
  return out;
}

Json Codec<cfg_provider::VariantConfig>::encode(const cfg_provider::VariantConfig &value) {
  Json out = Json::object();
  out["id"] = value.id;
  put(out, "settings", value.settings);
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  return out;
}

cfg_provider::ModelConfig Codec<cfg_provider::ModelConfig>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::ModelConfig out;
  out.modelID = fields.optional<std::string>("modelID");
  out.type = fields.optional<std::string>("type");
  out.family = fields.optional<std::string>("family");
  out.name = fields.optional<std::string>("name");
  out.releaseDate = fields.optional<std::string>("releaseDate");
  if (out.releaseDate && !isValidReleaseDate(*out.releaseDate)) fields.fail("releaseDate", "expected YYYY-MM-DD or YYYY-MM");
  out.compatibility = fields.optional<model_compatibility::Compatibility>("compatibility");
  out.package = fields.optional<std::string>("package");
  out.realtime = fields.optional<model::Realtime>("realtime");
  out.settings = fields.optional<cfg_provider::ModelSettings>("settings");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.body = fields.optional<std::map<std::string, Json>>("body");
  out.capabilities = fields.optional<cfg_provider::Capabilities>("capabilities");
  out.variants = fields.optional<std::vector<cfg_provider::VariantConfig>>("variants");
  if (fields.has("cost")) {
    const Json cost = fields.value().at("cost");
    if (cost.is_array()) {
      std::vector<cfg_provider::Cost> tiers;
      for (const Json &item : cost) tiers.push_back(decodeValue<cfg_provider::Cost>(item));
      out.cost = std::move(tiers);
    } else {
      out.cost = decodeValue<cfg_provider::Cost>(cost);
    }
  }
  out.disabled = fields.optional<bool>("disabled");
  out.limit = fields.optional<cfg_provider::Limit>("limit");
  return out;
}

Json Codec<cfg_provider::ModelConfig>::encode(const cfg_provider::ModelConfig &value) {
  Json out = Json::object();
  put(out, "modelID", value.modelID);
  put(out, "type", value.type);
  put(out, "family", value.family);
  put(out, "name", value.name);
  put(out, "releaseDate", value.releaseDate);
  put(out, "compatibility", value.compatibility);
  put(out, "package", value.package);
  put(out, "realtime", value.realtime);
  put(out, "settings", value.settings);
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  put(out, "capabilities", value.capabilities);
  put(out, "variants", value.variants);
  if (value.cost) {
    std::visit([&out](const auto &cost) { out["cost"] = encodeValue(cost); }, *value.cost);
  }
  put(out, "disabled", value.disabled);
  put(out, "limit", value.limit);
  return out;
}

cfg_provider::Info Codec<cfg_provider::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_provider::Info out;
  out.canonical = fields.optional<std::string>("canonical");
  out.name = fields.optional<std::string>("name");
  out.env = fields.optional<std::vector<std::string>>("env");
  out.package = fields.optional<std::string>("package");
  out.compatibility = fields.optional<model_compatibility::ProviderCompatibility>("compatibility");
  out.settings = fields.optional<cfg_provider::Settings>("settings");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.body = fields.optional<std::map<std::string, Json>>("body");
  out.identity = fields.optional<std::string>("identity");
  out.discovery = fields.optional<cfg_provider::Discovery>("discovery");
  out.models = fields.optional<std::map<std::string, cfg_provider::ModelConfig>>("models");
  return out;
}

Json Codec<cfg_provider::Info>::encode(const cfg_provider::Info &value) {
  Json out = Json::object();
  put(out, "canonical", value.canonical);
  put(out, "name", value.name);
  put(out, "env", value.env);
  put(out, "package", value.package);
  put(out, "compatibility", value.compatibility);
  put(out, "settings", value.settings);
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  put(out, "identity", value.identity);
  put(out, "discovery", value.discovery);
  put(out, "models", value.models);
  return out;
}

}  // namespace lazycode::schema
