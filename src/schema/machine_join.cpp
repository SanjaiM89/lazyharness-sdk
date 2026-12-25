#include "schema/machine_join.hpp"

#include <cmath>
#include <map>
#include <type_traits>

#include <nlohmann/json.hpp>

#include "util/base64.hpp"

namespace lazycode::schema::machine::join {

namespace {

constexpr uint64_t MAX_SAFE_INTEGER = 9007199254740991ull;

using OrderedJson = nlohmann::ordered_json;

std::vector<uint8_t> sampleKey() { return std::vector<uint8_t>(32, 0); }

OrderedJson encodeWire(const Value &value) {
  OrderedJson wire = OrderedJson::object();
  wire["v"] = 1;
  wire["home"] = util::bytesToBase64Url(value.home);
  wire["secret"] = util::bytesToBase64Url(value.secret);
  wire["expires"] = value.expires;
  OrderedJson reach = OrderedJson::array();
  for (const InviteReach &entry : value.reach) {
    std::visit(
        [&reach](const auto &item) {
          using T = std::decay_t<decltype(item)>;
          OrderedJson encoded = OrderedJson::object();
          if constexpr (std::is_same_v<T, Reach>) {
            encoded["type"] = "url";
            encoded["url"] = item.url;
          } else {
            encoded["type"] = "iroh";
            if (item.relays) encoded["relays"] = *item.relays;
          }
          reach.push_back(std::move(encoded));
        },
        entry);
  }
  wire["reach"] = std::move(reach);
  return wire;
}

std::optional<std::vector<uint8_t>> decodeKey(const Json &value) {
  if (!value.is_string()) return std::nullopt;
  auto bytes = util::base64UrlToBytes(value.get<std::string>());
  if (!bytes || bytes->size() != 32) return std::nullopt;
  return bytes;
}

bool decodeExpires(const Json &value, int64_t &out) {
  if (!value.is_number()) return false;
  if (value.is_number_unsigned()) {
    const uint64_t number = value.get<uint64_t>();
    if (number > MAX_SAFE_INTEGER) return false;
    out = static_cast<int64_t>(number);
    return true;
  }
  if (value.is_number_integer()) {
    const int64_t number = value.get<int64_t>();
    if (number < 0 || static_cast<uint64_t>(number) > MAX_SAFE_INTEGER) return false;
    out = number;
    return true;
  }
  const double number = value.get<double>();
  if (!std::isfinite(number) || number != std::floor(number) || number < 0 ||
      number > static_cast<double>(MAX_SAFE_INTEGER)) {
    return false;
  }
  out = static_cast<int64_t>(number);
  return true;
}

std::optional<Value> decodeWire(const std::string &text) {
  const Json wire = Json::parse(text, nullptr, false);
  if (wire.is_discarded() || !wire.is_object()) return std::nullopt;

  const auto v = wire.find("v");
  if (v == wire.end() || !v->is_number()) return std::nullopt;
  if (!((v->is_number_unsigned() && v->get<uint64_t>() == 1) ||
        (v->is_number_integer() && v->get<int64_t>() == 1) ||
        (v->is_number_float() && v->get<double>() == 1.0))) {
    return std::nullopt;
  }

  const auto homeField = wire.find("home");
  const auto secretField = wire.find("secret");
  const auto expiresField = wire.find("expires");
  const auto reachField = wire.find("reach");
  if (homeField == wire.end() || secretField == wire.end() || expiresField == wire.end() || reachField == wire.end()) {
    return std::nullopt;
  }

  auto home = decodeKey(*homeField);
  auto secret = decodeKey(*secretField);
  if (!home || !secret) return std::nullopt;

  int64_t expires = 0;
  if (!decodeExpires(*expiresField, expires)) return std::nullopt;

  if (!reachField->is_array()) return std::nullopt;
  std::vector<InviteReach> reach;
  for (const Json &entry : *reachField) {
    // Record(String, Unknown) accepts only objects; a malformed entry rejects
    // the whole wire, while an object this worker cannot use is dropped.
    if (!entry.is_object()) return std::nullopt;
    auto decoded = lazycode::schema::decode<InviteReach>(entry);
    if (decoded) reach.push_back(std::move(decoded.value()));
  }

  Value out;
  out.v = 1;
  out.home = std::move(*home);
  out.secret = std::move(*secret);
  out.expires = expires;
  out.reach = std::move(reach);
  return out;
}

}  // namespace

std::string encode(const Value &value) {
  const std::string json = encodeWire(value).dump();
  return std::string(PREFIX) +
         util::bytesToBase64Url(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(json.data()), json.size()));
}

size_t encodedLength(const std::vector<InviteReach> &reach, int64_t expires) {
  Value value;
  value.home = sampleKey();
  value.secret = sampleKey();
  value.expires = expires;
  value.reach = reach;
  return encode(value).size();
}

std::optional<Value> decode(std::string_view text) {
  if (text.size() > MAX_LENGTH || !text.starts_with(PREFIX)) return std::nullopt;
  const std::string_view encoded = text.substr(PREFIX.size());
  auto bytes = util::base64UrlToBytes(encoded);
  if (!bytes) return std::nullopt;
  // Json::parse replaces nothing: bytes are UTF-8 text from the base64url body.
  const std::string json(bytes->begin(), bytes->end());
  return decodeWire(json);
}

}  // namespace lazycode::schema::machine::join
