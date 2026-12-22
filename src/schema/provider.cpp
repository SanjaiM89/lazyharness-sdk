#include "schema/provider.hpp"

namespace lazycode::schema::provider {
namespace {

template <class T>
T fromString(const std::string &text, const char *what, const Json &value) {
  const auto parsed = T::parse(text);
  if (!parsed) detail::mismatch(what, value);
  return *parsed;
}

}  // namespace

std::string_view toString(Activation value) {
  switch (value) {
    case Activation::auto_: return "auto";
    case Activation::enabled: return "enabled";
    case Activation::disabled: return "disabled";
  }
  return "auto";
}

std::optional<Activation> activationFromString(std::string_view value) {
  if (value == "auto") return Activation::auto_;
  if (value == "enabled") return Activation::enabled;
  if (value == "disabled") return Activation::disabled;
  return std::nullopt;
}

std::string_view toString(Compaction value) { return value == Compaction::summary ? "summary" : "native"; }
std::string_view toString(Transport value) { return value == Transport::http ? "http" : "websocket"; }
std::string_view toString(Encoding value) {
  switch (value) {
    case Encoding::zstd: return "zstd";
    case Encoding::gzip: return "gzip";
    case Encoding::none: return "none";
  }
  return "none";
}

Info empty(const ID &id) { return Info{id, std::nullopt, std::nullopt, id, Activation::auto_, "", std::nullopt}; }

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "provider.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::provider

namespace lazycode::schema {
namespace prov = provider;

prov::Activation Codec<prov::Activation>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = prov::activationFromString(text);
  if (!parsed) detail::mismatch("an activation", value);
  return *parsed;
}

Json Codec<prov::Activation>::encode(prov::Activation value) { return std::string(prov::toString(value)); }

prov::Compaction Codec<prov::Compaction>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "summary") return prov::Compaction::summary;
  if (type == "native") return prov::Compaction::native;
  fields.fail("type", "unknown compaction type");
}

Json Codec<prov::Compaction>::encode(prov::Compaction value) { return Json{{"type", prov::toString(value)}}; }

prov::Transport Codec<prov::Transport>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "http") return prov::Transport::http;
  if (text == "websocket") return prov::Transport::websocket;
  detail::mismatch("a transport", value);
}

Json Codec<prov::Transport>::encode(prov::Transport value) { return std::string(prov::toString(value)); }

prov::Encoding Codec<prov::Encoding>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "zstd") return prov::Encoding::zstd;
  if (text == "gzip") return prov::Encoding::gzip;
  if (text == "none") return prov::Encoding::none;
  detail::mismatch("an encoding", value);
}

Json Codec<prov::Encoding>::encode(prov::Encoding value) { return std::string(prov::toString(value)); }

prov::CacheWarming Codec<prov::CacheWarming>::decode(const Json &value) {
  if (value.is_boolean()) return value.get<bool>();
  ObjectDecoder fields(value);
  prov::CacheWarmingSettings out;
  out.interval = fields.optional<std::string>("interval");
  out.duration = fields.optional<std::string>("duration");
  return out;
}

Json Codec<prov::CacheWarming>::encode(const prov::CacheWarming &value) {
  if (const auto *flag = std::get_if<bool>(&value)) return *flag;
  const auto &settings = std::get<prov::CacheWarmingSettings>(value);
  Json out = Json::object();
  put(out, "interval", settings.interval);
  put(out, "duration", settings.duration);
  return out;
}

prov::Cache Codec<prov::Cache>::decode(const Json &value) {
  ObjectDecoder fields(value);
  prov::Cache out;
  out.ttl = fields.optional<std::string>("ttl");
  if (out.ttl) {
    // ^\d+(ms|s|m|h|d)$
    const std::string &ttl = *out.ttl;
    size_t digits = 0;
    while (digits < ttl.size() && ttl[digits] >= '0' && ttl[digits] <= '9') digits++;
    const std::string unit = ttl.substr(digits);
    if (digits == 0 || (unit != "ms" && unit != "s" && unit != "m" && unit != "h" && unit != "d")) {
      fields.fail("ttl", "invalid cache TTL");
    }
  }
  out.warming = fields.optional<prov::CacheWarming>("warming");
  return out;
}

Json Codec<prov::Cache>::encode(const prov::Cache &value) {
  Json out = Json::object();
  put(out, "ttl", value.ttl);
  put(out, "warming", value.warming);
  return out;
}

prov::Timeout Codec<prov::Timeout>::decode(const Json &value) {
  if (value.is_boolean()) {
    if (value.get<bool>()) detail::mismatch("false or a number", value);
    return false;
  }
  return value.get<double>();
}

Json Codec<prov::Timeout>::encode(const prov::Timeout &value) {
  if (const auto *flag = std::get_if<bool>(&value)) return *flag;
  return std::get<double>(value);
}

prov::Tls Codec<prov::Tls>::decode(const Json &value) {
  ObjectDecoder fields(value);
  prov::Tls out;
  out.cert = fields.required<std::string>("cert");
  out.key = fields.required<std::string>("key");
  out.passphrase = fields.optional<std::string>("passphrase");
  return out;
}

Json Codec<prov::Tls>::encode(const prov::Tls &value) {
  Json out = Json::object();
  put(out, "cert", value.cert);
  put(out, "key", value.key);
  put(out, "passphrase", value.passphrase);
  return out;
}

prov::Settings Codec<prov::Settings>::decode(const Json &value) {
  ObjectDecoder fields(value);
  prov::Settings out;
  out.timeout = fields.optional<prov::Timeout>("timeout");
  out.headerTimeout = fields.optional<prov::Timeout>("headerTimeout");
  out.chunkTimeout = fields.optional<prov::Timeout>("chunkTimeout");
  out.compaction = fields.optional<prov::Compaction>("compaction");
  out.cache = fields.optional<prov::Cache>("cache");
  out.transport = fields.optional<prov::Transport>("transport");
  out.encoding = fields.optional<prov::Encoding>("encoding");
  out.tls = fields.optional<prov::Tls>("tls");
  if (value.is_object()) {
    for (const auto &[key, item] : value.items()) {
      if (key == "timeout" || key == "headerTimeout" || key == "chunkTimeout" || key == "compaction" || key == "cache" ||
          key == "transport" || key == "encoding" || key == "tls")
        continue;
      out.rest[key] = item;
    }
  }
  return out;
}

Json Codec<prov::Settings>::encode(const prov::Settings &value) {
  Json out = Json::object();
  put(out, "timeout", value.timeout);
  put(out, "headerTimeout", value.headerTimeout);
  put(out, "chunkTimeout", value.chunkTimeout);
  put(out, "compaction", value.compaction);
  put(out, "cache", value.cache);
  put(out, "transport", value.transport);
  put(out, "encoding", value.encoding);
  put(out, "tls", value.tls);
  for (const auto &[key, item] : value.rest) out[key] = item;
  return out;
}

prov::Request Codec<prov::Request>::decode(const Json &value) {
  ObjectDecoder fields(value);
  prov::Request out;
  out.settings = fields.withDefault<prov::Settings>("settings", prov::Settings{});
  out.headers = fields.required<std::map<std::string, std::string>>("headers");
  out.body = fields.required<std::map<std::string, Json>>("body");
  return out;
}

Json Codec<prov::Request>::encode(const prov::Request &value) {
  Json out = Json::object();
  put(out, "settings", value.settings);
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  return out;
}

prov::Info Codec<prov::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  prov::Info out;
  out.id = fields.required<std::string>("id");
  out.canonical = fields.optional<std::string>("canonical");
  out.integrationID = fields.optional<std::string>("integrationID");
  out.name = fields.required<std::string>("name");
  out.activation = fields.required<prov::Activation>("activation");
  out.package = fields.required<std::string>("package");
  out.compatibility = fields.optional<model_compatibility::ProviderCompatibility>("compatibility");
  out.settings = fields.optional<prov::Settings>("settings");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.body = fields.optional<std::map<std::string, Json>>("body");
  if (fields.has("experimental")) {
    const Json &experimental = fields.value()["experimental"];
    ObjectDecoder inner(experimental, "experimental");
    prov::Info::Experimental decoded;
    decoded.identity = inner.optional<std::string>("identity");
    out.experimental = decoded;
  }
  return out;
}

Json Codec<prov::Info>::encode(const prov::Info &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "canonical", value.canonical);
  put(out, "integrationID", value.integrationID);
  put(out, "name", value.name);
  put(out, "activation", value.activation);
  put(out, "package", value.package);
  put(out, "compatibility", value.compatibility);
  put(out, "settings", value.settings);
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  if (value.experimental) {
    Json experimental = Json::object();
    put(experimental, "identity", value.experimental->identity);
    out["experimental"] = experimental;
  }
  return out;
}

}  // namespace lazycode::schema
