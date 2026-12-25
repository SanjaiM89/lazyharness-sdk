#include "schema/model.hpp"

#include <stdexcept>

namespace lazycode::schema::model {
namespace {

constexpr std::string_view invalidReferencePrefix = "Invalid model reference: ";

}  // namespace

Ref parseRef(const std::string &input) {
  const size_t providerEnd = input.find('/');
  if (providerEnd == std::string::npos || providerEnd == 0) throw std::invalid_argument(std::string(invalidReferencePrefix) + input);
  const std::string providerID = input.substr(0, providerEnd);
  const size_t variantStart = input.find('#', providerEnd + 1);
  const std::string id =
      input.substr(providerEnd + 1, variantStart == std::string::npos ? std::string::npos : variantStart - providerEnd - 1);
  std::optional<std::string> variant;
  if (variantStart != std::string::npos) variant = input.substr(variantStart + 1);
  if (id.empty() || providerID.find('#') != std::string::npos ||
      (variant && (variant->empty() || variant->find('#') != std::string::npos))) {
    throw std::invalid_argument(std::string(invalidReferencePrefix) + input);
  }
  return Ref{id, providerID, variant};
}

Parsed parse(const std::string &input) {
  const size_t index = input.find('/');
  if (index == std::string::npos) return Parsed{input, ""};
  return Parsed{input.substr(0, index), input.substr(index + 1)};
}

std::string_view toString(RealtimeAuth value) {
  switch (value) {
    case RealtimeAuth::ephemeral: return "ephemeral";
    case RealtimeAuth::none: return "none";
    case RealtimeAuth::direct: return "direct";
  }
  return "none";
}

std::string_view toString(RealtimeTransport value) { return value == RealtimeTransport::webrtc ? "webrtc" : "websocket"; }

Info defaultInfo(std::string_view providerID, const ID &id) {
  Info info;
  info.id = id;
  info.modelID = id;
  info.providerID = std::string(providerID);
  info.name = id;
  info.capabilities = Capabilities::defaults();
  info.variants = {};
  info.time = Info::Time{0};
  info.cost = {};
  info.status = "active";
  info.enabled = true;
  info.limit = Info::Limit{200000, std::nullopt, 32000};
  return info;
}

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "model.updated",
      .schema = {},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::model

namespace lazycode::schema {
namespace mdl = model;

mdl::Ref Codec<mdl::Ref>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Ref out;
  out.id = fields.required<std::string>("id");
  out.providerID = fields.required<std::string>("providerID");
  out.variant = fields.optional<std::string>("variant");
  return out;
}

Json Codec<mdl::Ref>::encode(const mdl::Ref &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "providerID", value.providerID);
  put(out, "variant", value.variant);
  return out;
}

mdl::Settings Codec<mdl::Settings>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Settings out;
  out.compaction = fields.optional<provider::Compaction>("compaction");
  out.cache = fields.optional<provider::Cache>("cache");
  out.encoding = fields.optional<provider::Encoding>("encoding");
  if (value.is_object()) {
    for (const auto &[key, item] : value.items()) {
      if (key == "compaction" || key == "cache" || key == "encoding") continue;
      out.rest[key] = item;
    }
  }
  return out;
}

Json Codec<mdl::Settings>::encode(const mdl::Settings &value) {
  Json out = Json::object();
  put(out, "compaction", value.compaction);
  put(out, "cache", value.cache);
  put(out, "encoding", value.encoding);
  for (const auto &[key, item] : value.rest) out[key] = item;
  return out;
}

mdl::VariantSettings Codec<mdl::VariantSettings>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::VariantSettings out;
  out.compaction = fields.optional<provider::Compaction>("compaction");
  out.encoding = fields.optional<provider::Encoding>("encoding");
  if (value.is_object()) {
    for (const auto &[key, item] : value.items()) {
      if (key == "compaction" || key == "encoding") continue;
      out.rest[key] = item;
    }
  }
  return out;
}

Json Codec<mdl::VariantSettings>::encode(const mdl::VariantSettings &value) {
  Json out = Json::object();
  put(out, "compaction", value.compaction);
  put(out, "encoding", value.encoding);
  for (const auto &[key, item] : value.rest) out[key] = item;
  return out;
}

mdl::Capabilities Codec<mdl::Capabilities>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Capabilities out;
  out.tools = fields.required<bool>("tools");
  out.freeform = fields.optional<std::vector<tool::FreeformFormat>>("freeform");
  out.input = fields.required<std::vector<std::string>>("input");
  out.output = fields.required<std::vector<std::string>>("output");
  out.temperature = fields.optional<bool>("temperature");
  return out;
}

Json Codec<mdl::Capabilities>::encode(const mdl::Capabilities &value) {
  Json out = Json::object();
  put(out, "tools", value.tools);
  put(out, "freeform", value.freeform);
  put(out, "input", value.input);
  put(out, "output", value.output);
  put(out, "temperature", value.temperature);
  return out;
}

mdl::Cost Codec<mdl::Cost>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Cost out;
  if (fields.has("tier")) {
    const Json &tier = fields.value()["tier"];
    ObjectDecoder tierFields(tier, "tier");
    if (tierFields.required<std::string>("type") != "context") tierFields.fail("type", "expected context");
    out.tier = mdl::CostTier{tierFields.required<int64_t>("size")};
  }
  out.input = fields.required<double>("input");
  out.output = fields.required<double>("output");
  const Json &cache = fields.value()["cache"];
  ObjectDecoder cacheFields(cache, "cache");
  out.cache = mdl::CostCache{cacheFields.required<double>("read"), cacheFields.required<double>("write")};
  return out;
}

Json Codec<mdl::Cost>::encode(const mdl::Cost &value) {
  Json out = Json::object();
  if (value.tier) out["tier"] = Json{{"type", "context"}, {"size", value.tier->size}};
  put(out, "input", value.input);
  put(out, "output", value.output);
  out["cache"] = Json{{"read", value.cache.read}, {"write", value.cache.write}};
  return out;
}

mdl::RealtimeAuth Codec<mdl::RealtimeAuth>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "ephemeral") return mdl::RealtimeAuth::ephemeral;
  if (text == "none") return mdl::RealtimeAuth::none;
  if (text == "direct") return mdl::RealtimeAuth::direct;
  detail::mismatch("a realtime auth", value);
}

Json Codec<mdl::RealtimeAuth>::encode(mdl::RealtimeAuth value) { return std::string(mdl::toString(value)); }

mdl::RealtimeTransport Codec<mdl::RealtimeTransport>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "webrtc") return mdl::RealtimeTransport::webrtc;
  if (text == "websocket") return mdl::RealtimeTransport::websocket;
  detail::mismatch("a realtime transport", value);
}

Json Codec<mdl::RealtimeTransport>::encode(mdl::RealtimeTransport value) { return std::string(mdl::toString(value)); }

mdl::Realtime Codec<mdl::Realtime>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Realtime out;
  out.protocol = fields.required<std::string>("protocol");
  out.transports = fields.optional<std::vector<mdl::RealtimeTransport>>("transports");
  out.auth = fields.optional<mdl::RealtimeAuth>("auth");
  return out;
}

Json Codec<mdl::Realtime>::encode(const mdl::Realtime &value) {
  Json out = Json::object();
  put(out, "protocol", value.protocol);
  put(out, "transports", value.transports);
  put(out, "auth", value.auth);
  return out;
}

mdl::Variant Codec<mdl::Variant>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Variant out;
  out.id = fields.required<std::string>("id");
  out.settings = fields.optional<mdl::VariantSettings>("settings");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.body = fields.optional<std::map<std::string, Json>>("body");
  return out;
}

Json Codec<mdl::Variant>::encode(const mdl::Variant &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "settings", value.settings);
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  return out;
}

mdl::Speed Codec<mdl::Speed>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Speed out;
  out.base = fields.required<std::string>("base");
  out.id = fields.required<std::string>("id");
  out.faster = fields.required<bool>("faster");
  return out;
}

Json Codec<mdl::Speed>::encode(const mdl::Speed &value) {
  Json out = Json::object();
  put(out, "base", value.base);
  put(out, "id", value.id);
  put(out, "faster", value.faster);
  return out;
}

mdl::Promotion Codec<mdl::Promotion>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Promotion out;
  out.factor = fields.required<double>("factor");
  out.until = fields.required<std::string>("until");
  return out;
}

Json Codec<mdl::Promotion>::encode(const mdl::Promotion &value) {
  Json out = Json::object();
  put(out, "factor", value.factor);
  put(out, "until", value.until);
  return out;
}

mdl::Info Codec<mdl::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mdl::Info out;
  out.id = fields.required<std::string>("id");
  out.modelID = fields.required<std::string>("modelID");
  out.providerID = fields.required<std::string>("providerID");
  out.canonical = fields.optional<std::string>("canonical");
  out.type = fields.optional<std::string>("type");
  out.family = fields.optional<std::string>("family");
  out.name = fields.required<std::string>("name");
  out.compatibility = fields.optional<model_compatibility::Compatibility>("compatibility");
  out.package = fields.optional<std::string>("package");
  out.realtime = fields.optional<mdl::Realtime>("realtime");
  out.settings = fields.optional<mdl::Settings>("settings");
  out.headers = fields.optional<std::map<std::string, std::string>>("headers");
  out.body = fields.optional<std::map<std::string, Json>>("body");
  out.capabilities = fields.required<mdl::Capabilities>("capabilities");
  out.variants = fields.required<std::vector<mdl::Variant>>("variants");
  if (fields.has("experimental")) {
    const Json &experimental = fields.value()["experimental"];
    ObjectDecoder inner(experimental, "experimental");
    mdl::Info::Experimental decoded;
    decoded.speed = inner.optional<mdl::Speed>("speed");
    decoded.promotion = inner.optional<mdl::Promotion>("promotion");
    decoded.defaultVariant = inner.optional<std::string>("defaultVariant");
    out.experimental = decoded;
  }
  const Json &time = fields.value()["time"];
  {
    ObjectDecoder timeFields(time, "time");
    out.time.released = timeFields.required<double>("released");
  }
  out.cost = fields.required<std::vector<mdl::Cost>>("cost");
  out.status = fields.required<std::string>("status");
  if (out.status != "alpha" && out.status != "beta" && out.status != "deprecated" && out.status != "active") {
    fields.fail("status", "unknown status");
  }
  out.enabled = fields.required<bool>("enabled");
  const Json &limit = fields.value()["limit"];
  {
    ObjectDecoder limitFields(limit, "limit");
    out.limit.context = limitFields.required<int64_t>("context");
    out.limit.input = limitFields.optional<int64_t>("input");
    out.limit.output = limitFields.required<int64_t>("output");
  }
  return out;
}

Json Codec<mdl::Info>::encode(const mdl::Info &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "modelID", value.modelID);
  put(out, "providerID", value.providerID);
  put(out, "canonical", value.canonical);
  put(out, "type", value.type);
  put(out, "family", value.family);
  put(out, "name", value.name);
  put(out, "compatibility", value.compatibility);
  put(out, "package", value.package);
  put(out, "realtime", value.realtime);
  put(out, "settings", value.settings);
  put(out, "headers", value.headers);
  put(out, "body", value.body);
  put(out, "capabilities", value.capabilities);
  put(out, "variants", value.variants);
  if (value.experimental) {
    Json experimental = Json::object();
    put(experimental, "speed", value.experimental->speed);
    put(experimental, "promotion", value.experimental->promotion);
    put(experimental, "defaultVariant", value.experimental->defaultVariant);
    out["experimental"] = experimental;
  }
  out["time"] = Json{{"released", value.time.released}};
  put(out, "cost", value.cost);
  put(out, "status", value.status);
  put(out, "enabled", value.enabled);
  Json limit = Json::object();
  put(limit, "context", value.limit.context);
  put(limit, "input", value.limit.input);
  put(limit, "output", value.limit.output);
  out["limit"] = limit;
  return out;
}

}  // namespace lazycode::schema
