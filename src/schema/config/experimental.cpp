#include "schema/config/experimental.hpp"

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

#include "schema/automation.hpp"
#include "schema/config/flag.hpp"
#include "schema/machine.hpp"

namespace lazycode::schema {
namespace cfg_experimental = config::experimental;

namespace {

std::string durationString(double millis) {
  if (std::isfinite(millis) && std::floor(millis) == millis && millis >= -9007199254740991.0 &&
      millis <= 9007199254740991.0) {
    return std::to_string(static_cast<int64_t>(millis)) + " millis";
  }
  std::ostringstream out;
  out << std::setprecision(17) << millis << " millis";
  return out.str();
}

}  // namespace

cfg_experimental::Info Codec<cfg_experimental::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_experimental::Info out;
  out.portable_shell_scanner = fields.optional<bool>("portable_shell_scanner");
  out.codemode_vm = fields.optional<bool>("codemode_vm");
  out.session_tools = fields.optional<bool>("session_tools");
  out.all_flags = fields.optional<bool>("all_flags");
  for (const auto &[key, description] : config::flag::registry()) {
    (void)description;
    out.flags.emplace(key, fields.optional<bool>(key));
  }
  if (fields.has("video_generate")) {
    const Json item = fields.value().at("video_generate");
    if (item.is_boolean()) {
      out.video_generate = item.get<bool>();
    } else {
      if (!item.is_object()) fields.fail("video_generate", "expected a boolean or object");
      ObjectDecoder videoFields(item);
      cfg_experimental::VideoGenerate video;
      video.model = videoFields.optional<config::model::Selection>("model");
      video.duration = videoFields.optional<int64_t>("duration");
      if (video.duration && *video.duration <= 0) videoFields.fail("duration", "expected a positive integer");
      out.video_generate = std::move(video);
    }
  }
  out.part_rows = fields.optional<bool>("part_rows");
  if (fields.has("image_generate")) {
    const Json item = fields.value().at("image_generate");
    if (item.is_boolean()) {
      out.image_generate = item.get<bool>();
    } else {
      if (!item.is_object()) fields.fail("image_generate", "expected a boolean or object");
      ObjectDecoder imageFields(item);
      cfg_experimental::ImageGenerate image;
      image.model = imageFields.optional<config::model::Selection>("model");
      out.image_generate = std::move(image);
    }
  }
  out.subagent_depth = fields.optional<int64_t>("subagent_depth");
  if (out.subagent_depth && *out.subagent_depth < 0)
    fields.fail("subagent_depth", "expected a non-negative integer");
  if (fields.has("location_idle_timeout")) {
    const Json item = fields.value().at("location_idle_timeout");
    if (item.is_boolean()) {
      if (item.get<bool>()) fields.fail("location_idle_timeout", "expected false");
      out.location_idle_timeout = false;
    } else {
      const std::string duration = Codec<std::string>::decode(item);
      if (!automation::durationMillis(duration)) fields.fail("location_idle_timeout", "expected a duration");
      out.location_idle_timeout = duration;
    }
  }
  if (fields.has("machine_relays")) {
    const Json item = fields.value().at("machine_relays");
    if (item.is_boolean()) {
      if (item.get<bool>()) fields.fail("machine_relays", "expected false");
      out.machine_relays = false;
    } else {
      std::vector<std::string> relays = Codec<std::vector<std::string>>::decode(item);
      for (const auto &relay : relays) {
        if (!machine::isRelayUrl(relay)) fields.fail("machine_relays", "expected an http(s) relay URL");
      }
      out.machine_relays = std::move(relays);
    }
  }
  out.policies = fields.optional<std::vector<config::policy::Info>>("policies");
  return out;
}

Json Codec<cfg_experimental::Info>::encode(const cfg_experimental::Info &value) {
  Json out = Json::object();
  put(out, "portable_shell_scanner", value.portable_shell_scanner);
  put(out, "codemode_vm", value.codemode_vm);
  put(out, "session_tools", value.session_tools);
  put(out, "all_flags", value.all_flags);
  for (const auto &[key, enabled] : value.flags) put(out, key.c_str(), enabled);
  if (value.video_generate) {
    if (std::holds_alternative<bool>(*value.video_generate)) {
      out["video_generate"] = std::get<bool>(*value.video_generate);
    } else {
      const auto &video = std::get<cfg_experimental::VideoGenerate>(*value.video_generate);
      Json encoded = Json::object();
      put(encoded, "model", video.model);
      put(encoded, "duration", video.duration);
      out["video_generate"] = std::move(encoded);
    }
  }
  put(out, "part_rows", value.part_rows);
  if (value.image_generate) {
    if (std::holds_alternative<bool>(*value.image_generate)) {
      out["image_generate"] = std::get<bool>(*value.image_generate);
    } else {
      const auto &image = std::get<cfg_experimental::ImageGenerate>(*value.image_generate);
      Json encoded = Json::object();
      put(encoded, "model", image.model);
      out["image_generate"] = std::move(encoded);
    }
  }
  put(out, "subagent_depth", value.subagent_depth);
  if (value.location_idle_timeout) {
    std::visit(
        [&out](const auto &item) {
          using T = std::decay_t<decltype(item)>;
          if constexpr (std::is_same_v<T, bool>) {
            out["location_idle_timeout"] = item;
          } else {
            const auto millis = automation::durationMillis(item);
            out["location_idle_timeout"] = millis ? durationString(*millis) : item;
          }
        },
        *value.location_idle_timeout);
  }
  if (value.machine_relays) {
    std::visit([&out](const auto &item) { out["machine_relays"] = encodeValue(item); }, *value.machine_relays);
  }
  put(out, "policies", value.policies);
  return out;
}

}  // namespace lazycode::schema
