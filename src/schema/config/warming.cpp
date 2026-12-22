#include "schema/config/warming.hpp"

#include "schema/automation.hpp"

namespace lazycode::schema {
namespace cfg_warming = config::warming;

cfg_warming::Info Codec<cfg_warming::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_warming::Info out;
  out.prompt = fields.optional<std::string>("prompt");
  if (fields.has("interval")) {
    const std::string interval = fields.required<std::string>("interval");
    if (interval != "auto" && !automation::durationMillis(interval))
      fields.fail("interval", "expected auto or a duration");
    out.interval = interval;
  }
  if (fields.has("duration")) {
    const std::string duration = fields.required<std::string>("duration");
    if (!automation::durationMillis(duration)) fields.fail("duration", "expected a duration");
    out.duration = duration;
  }
  return out;
}

Json Codec<cfg_warming::Info>::encode(const cfg_warming::Info &value) {
  Json out = Json::object();
  put(out, "prompt", value.prompt);
  put(out, "interval", value.interval);
  put(out, "duration", value.duration);
  return out;
}

cfg_warming::Warming Codec<cfg_warming::Warming>::decode(const Json &value) {
  if (value.is_boolean()) return value.get<bool>();
  return Codec<cfg_warming::Info>::decode(value);
}

Json Codec<cfg_warming::Warming>::encode(const cfg_warming::Warming &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) return Json(item);
        else return encodeValue(item);
      },
      value);
}

}  // namespace lazycode::schema
