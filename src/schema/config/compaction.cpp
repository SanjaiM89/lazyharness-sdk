#include "schema/config/compaction.hpp"

namespace lazycode::schema::config::compaction {

bool isValidPercent(std::string_view value) {
  if (value.size() < 2 || value.back() != '%') return false;
  const std::string number(value.substr(0, value.size() - 1));
  const size_t dot = number.find('.');
  const std::string integral = number.substr(0, dot);
  if (integral.empty() || integral.size() > 2) return false;
  if (integral[0] < '1' || integral[0] > '9') return false;
  for (size_t index = 1; index < integral.size(); index++) {
    if (integral[index] < '0' || integral[index] > '9') return false;
  }
  if (dot == std::string::npos) return true;
  const std::string fraction = number.substr(dot + 1);
  if (fraction.empty()) return false;
  for (const char digit : fraction) {
    if (digit < '0' || digit > '9') return false;
  }
  return true;
}

}  // namespace lazycode::schema::config::compaction

namespace lazycode::schema {
namespace cfg_compaction = config::compaction;

cfg_compaction::Keep Codec<cfg_compaction::Keep>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_compaction::Keep out;
  out.tokens = fields.optional<int64_t>("tokens");
  if (out.tokens && *out.tokens < 0) fields.fail("tokens", "expected a non-negative integer");
  return out;
}

Json Codec<cfg_compaction::Keep>::encode(const cfg_compaction::Keep &value) {
  Json out = Json::object();
  put(out, "tokens", value.tokens);
  return out;
}

cfg_compaction::Buffer Codec<cfg_compaction::Buffer>::decode(const Json &value) {
  if (value.is_string()) {
    const std::string text = value.get<std::string>();
    if (!cfg_compaction::isValidPercent(text)) detail::mismatch("a percentage", value);
    return text;
  }
  if (value.is_number()) {
    const int64_t count = Codec<int64_t>::decode(value);
    if (count < 0) detail::mismatch("a non-negative integer", value);
    return count;
  }
  detail::mismatch("a percentage or token count", value);
}

Json Codec<cfg_compaction::Buffer>::encode(const cfg_compaction::Buffer &value) {
  return std::visit([](const auto &item) { return Json(item); }, value);
}

cfg_compaction::Info Codec<cfg_compaction::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_compaction::Info out;
  out.auto_ = fields.optional<bool>("auto");
  out.background = fields.optional<bool>("background");
  out.keep = fields.optional<cfg_compaction::Keep>("keep");
  if (fields.has("buffer")) out.buffer = Codec<cfg_compaction::Buffer>::decode(fields.value().at("buffer"));
  return out;
}

Json Codec<cfg_compaction::Info>::encode(const cfg_compaction::Info &value) {
  Json out = Json::object();
  put(out, "auto", value.auto_);
  put(out, "background", value.background);
  put(out, "keep", value.keep);
  if (value.buffer) out["buffer"] = encodeValue(*value.buffer);
  return out;
}

}  // namespace lazycode::schema
