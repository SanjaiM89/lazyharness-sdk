#include "schema/push.hpp"

namespace lazycode::schema::push {

bool isValidDeviceID(std::string_view value) {
  if (value.size() != 36) return false;
  for (size_t index = 0; index < value.size(); index++) {
    const char letter = value[index];
    if (index == 8 || index == 13 || index == 18 || index == 23) {
      if (letter != '-') return false;
      continue;
    }
    if (!((letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f'))) return false;
  }
  return true;
}

std::string_view toString(Level value) {
  switch (value) {
    case Level::all: return "all";
    case Level::attention: return "attention";
    case Level::none: return "none";
  }
  return "all";
}

std::optional<Level> levelFromString(std::string_view value) {
  if (value == "all") return Level::all;
  if (value == "attention") return Level::attention;
  if (value == "none") return Level::none;
  return std::nullopt;
}

std::string_view toString(Platform value) { return value == Platform::android ? "android" : "ios"; }

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "experimental.push.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::push

namespace lazycode::schema {
namespace push_ns = push;

namespace {

push::Platform decodePlatform(ObjectDecoder &fields) {
  const std::string text = fields.required<std::string>("platform");
  if (text == "android") return push::Platform::android;
  if (text == "ios") return push::Platform::ios;
  fields.fail("platform", "unknown platform");
}

}  // namespace

push::Level Codec<push::Level>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = push::levelFromString(text);
  if (!parsed) detail::mismatch("a push level", value);
  return *parsed;
}

Json Codec<push::Level>::encode(push::Level value) { return std::string(push::toString(value)); }

push::Bell Codec<push::Bell>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::Bell out;
  out.level = fields.required<push::Level>("level");
  out.until = fields.optional<int64_t>("until");
  return out;
}

Json Codec<push::Bell>::encode(const push::Bell &value) {
  Json out = Json::object();
  out["level"] = push::toString(value.level);
  put(out, "until", value.until);
  return out;
}

push::Settings Codec<push::Settings>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::Settings out;
  out.paused = fields.required<bool>("paused");
  out.until = fields.optional<int64_t>("until");
  return out;
}

Json Codec<push::Settings>::encode(const push::Settings &value) {
  Json out = Json::object();
  out["paused"] = value.paused;
  put(out, "until", value.until);
  return out;
}

push::DeviceSettings Codec<push::DeviceSettings>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::DeviceSettings out;
  out.default_ = fields.required<push::Level>("default");
  return out;
}

Json Codec<push::DeviceSettings>::encode(const push::DeviceSettings &value) {
  return Json{{"default", push::toString(value.default_)}};
}

push::Platform Codec<push::Platform>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "android") return push::Platform::android;
  if (text == "ios") return push::Platform::ios;
  detail::mismatch("a platform", value);
}

Json Codec<push::Platform>::encode(push::Platform value) { return std::string(push::toString(value)); }

push::Register Codec<push::Register>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::Register out;
  out.callbackURL = fields.required<std::string>("callbackURL");
  out.expiresAt = fields.required<int64_t>("expiresAt");
  if (out.expiresAt < 0) fields.fail("expiresAt", "expected a non-negative integer");
  out.publicKey = fields.required<std::string>("publicKey");
  out.platform = decodePlatform(fields);
  out.name = fields.required<std::string>("name");
  out.settings = fields.optional<push::DeviceSettings>("settings");
  return out;
}

Json Codec<push::Register>::encode(const push::Register &value) {
  Json out = Json::object();
  out["callbackURL"] = value.callbackURL;
  out["expiresAt"] = value.expiresAt;
  out["publicKey"] = value.publicKey;
  out["platform"] = push::toString(value.platform);
  out["name"] = value.name;
  put(out, "settings", value.settings);
  return out;
}

push::Registered Codec<push::Registered>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::Registered out;
  out.publicKey = fields.required<std::string>("publicKey");
  return out;
}

Json Codec<push::Registered>::encode(const push::Registered &value) {
  return Json{{"publicKey", value.publicKey}};
}

push::DevicePatch Codec<push::DevicePatch>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::DevicePatch out;
  out.paused = fields.optional<bool>("paused");
  out.settings = fields.optional<push::DeviceSettings>("settings");
  return out;
}

Json Codec<push::DevicePatch>::encode(const push::DevicePatch &value) {
  Json out = Json::object();
  put(out, "paused", value.paused);
  put(out, "settings", value.settings);
  return out;
}

push::Device Codec<push::Device>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::Device out;
  out.id = fields.required<std::string>("id");
  if (!push::isValidDeviceID(out.id)) fields.fail("id", "expected a lowercase canonical UUID");
  out.name = fields.required<std::string>("name");
  out.platform = decodePlatform(fields);
  out.expiresAt = fields.required<int64_t>("expiresAt");
  if (out.expiresAt < 0) fields.fail("expiresAt", "expected a non-negative integer");
  out.settings = fields.required<push::DeviceSettings>("settings");
  out.paused = fields.required<bool>("paused");
  out.sessions = fields.required<std::map<std::string, push::Bell>>("sessions");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.created = timeFields.required<int64_t>("created");
  if (out.time.created < 0) timeFields.fail("created", "expected a non-negative integer");
  out.time.updated = timeFields.required<int64_t>("updated");
  if (out.time.updated < 0) timeFields.fail("updated", "expected a non-negative integer");
  return out;
}

Json Codec<push::Device>::encode(const push::Device &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["name"] = value.name;
  out["platform"] = push::toString(value.platform);
  out["expiresAt"] = value.expiresAt;
  out["settings"] = encodeValue(value.settings);
  out["paused"] = value.paused;
  out["sessions"] = encodeValue(value.sessions);
  out["time"] = Json{{"created", value.time.created}, {"updated", value.time.updated}};
  return out;
}

push::Info Codec<push::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  push::Info out;
  out.settings = fields.required<push::Settings>("settings");
  out.devices = fields.required<std::vector<push::Device>>("devices");
  out.sessions = fields.required<std::map<std::string, push::Bell>>("sessions");
  return out;
}

Json Codec<push::Info>::encode(const push::Info &value) {
  Json out = Json::object();
  out["settings"] = encodeValue(value.settings);
  out["devices"] = encodeValue(value.devices);
  out["sessions"] = encodeValue(value.sessions);
  return out;
}

}  // namespace lazycode::schema
