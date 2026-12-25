#include "ai/protocols/utils/media_input.hpp"

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include "ai/protocols/shared.hpp"
#include "ai/schema/options.hpp"
#include "ai/utils/json.hpp"
#include "util/base64.hpp"

namespace lazycode::ai::protocols::utils::media_input {

namespace {

bool isScalar(const Json &value) {
  return value.is_string() || value.is_number() || value.is_boolean();
}

bool isScalarArray(const Json &value) {
  if (!value.is_array()) return false;
  for (const auto &item : value) {
    if (!isScalar(item)) return false;
  }
  return true;
}

// JavaScript String(value) for the scalar JSON values query parameters accept.
std::string scalarString(const Json &value) {
  if (value.is_string()) return value.get<std::string>();
  if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
  if (value.is_number_integer()) return std::to_string(value.get<long long>());
  if (value.is_number_unsigned()) return std::to_string(value.get<unsigned long long>());
  if (value.is_number_float()) {
    const double number = value.get<double>();
    if (std::isfinite(number) && std::floor(number) == number && std::abs(number) < 1e21) {
      return std::to_string(static_cast<long long>(number));
    }
    return value.dump();
  }
  return value.dump();
}

schema::Defect decodeDefect(const std::invalid_argument &error) {
  return schema::Defect{"Error", error.what(), std::nullopt};
}

}  // namespace

void FormData::append(std::string name, std::string value) {
  parts.push_back(Part{std::move(name), std::move(value), std::nullopt});
}

void FormData::append(std::string name, Blob value, std::optional<std::string> filename) {
  parts.push_back(Part{std::move(name), std::move(value), std::move(filename)});
}

lazycode::Result<std::vector<uint8_t>, schema::AIError> inlineBytes(const std::string &route,
                                                                    const media::Asset &asset) {
  using Outcome = lazycode::Result<std::vector<uint8_t>, schema::AIError>;
  if (const auto *raw = std::get_if<media::BytesSource>(&asset.source)) return Outcome::ok(raw->data);
  const auto inlineValue = asset.inline_();
  if (!inlineValue) return Outcome::err(shared::inlineRequired(route, asset));
  try {
    return Outcome::ok(lazycode::util::base64ToBytes(inlineValue->base64));
  } catch (const std::invalid_argument &error) {
    return Outcome::err(
        shared::invalidRequest(route + " media contains invalid base64 data", decodeDefect(error)));
  }
}

Blob blob(const std::vector<uint8_t> &data, std::string mediaType) { return Blob{data, std::move(mediaType)}; }

lazycode::Result<Query, schema::AIError> query(const std::string &route, const Json &values) {
  using Outcome = lazycode::Result<Query, schema::AIError>;
  if (!values.is_object()) {
    return Outcome::err(shared::invalidRequest(route + " query values must be an object"));
  }
  Query out;
  for (auto it = values.begin(); it != values.end(); ++it) {
    const std::string &key = it.key();
    const Json &value = it.value();
    if (isScalar(value)) {
      out[key] = scalarString(value);
    } else if (isScalarArray(value)) {
      std::vector<std::string> items;
      items.reserve(value.size());
      for (const auto &item : value) items.push_back(scalarString(item));
      out[key] = std::move(items);
    } else {
      return Outcome::err(
          shared::invalidRequest(route + " cannot send \"" + key + "\" as a query parameter"));
    }
  }
  return Outcome::ok(std::move(out));
}

std::optional<std::string> refID(const media::Asset &asset, const schema::ProviderID &provider) {
  if (const auto *ref = std::get_if<media::RefSource>(&asset.source)) {
    if (ref->provider == provider) return ref->id;
  }
  return std::nullopt;
}

lazycode::Result<media::Asset, schema::AIError> decodedAsset(const Invalid &invalid, const std::string &label,
                                                             const std::string &data,
                                                             std::optional<std::string> mediaType,
                                                             media::AssetOptions options) {
  using Outcome = lazycode::Result<media::Asset, schema::AIError>;
  try {
    auto bytes = lazycode::util::base64ToBytes(data);
    return Outcome::ok(media::bytes(bytes, std::move(mediaType), std::move(options)));
  } catch (const std::invalid_argument &error) {
    return Outcome::err(invalid(label + " contains invalid base64 data", decodeDefect(error)));
  }
}

lazycode::Result<media::Asset, schema::AIError> imageOutput(const Invalid &invalid, const std::string &label,
                                                            const ImageOutputItem &item,
                                                            std::optional<std::string> mediaType,
                                                            media::AssetOptions options) {
  using Outcome = lazycode::Result<media::Asset, schema::AIError>;
  if (item.b64_json && !item.b64_json->empty()) {
    return decodedAsset(invalid, label, *item.b64_json, std::move(mediaType), std::move(options));
  }
  if (item.url && item.url->starts_with("data:")) {
    auto asset = media::parseDataUrl(*item.url, std::move(options));
    if (!asset) return Outcome::err(invalid(label + " has an invalid data URL", std::nullopt));
    return Outcome::ok(std::move(*asset));
  }
  if (item.url && !item.url->empty()) {
    return Outcome::ok(media::url(*item.url, std::move(mediaType), std::nullopt, std::move(options)));
  }
  return Outcome::err(invalid(label + " has neither image data nor a URL", std::nullopt));
}

void appendFields(FormData &form, const Json &fields, const AppendFieldsOptions &options) {
  Json overlay = Json::object();
  if (options.overlay && options.overlay->is_object()) {
    for (auto it = options.overlay->begin(); it != options.overlay->end(); ++it) {
      if (!options.reserved.contains(it.key())) overlay[it.key()] = it.value();
    }
  }
  const auto merged =
      schema::mergeJsonRecords({std::optional<Json>(fields), std::optional<Json>(std::move(overlay))});
  if (!merged) return;
  for (auto it = merged->begin(); it != merged->end(); ++it) {
    const std::string &key = it.key();
    const Json &value = it.value();
    if (options.repeatArrays != RepeatArrays::none && isScalarArray(value)) {
      const std::string name = options.repeatArrays == RepeatArrays::brackets ? key + "[]" : key;
      for (const auto &item : value) form.append(name, scalarString(item));
      continue;
    }
    if (value.is_string()) form.append(key, value.get<std::string>());
    else form.append(key, lazycode::ai::utils::json::encodeJson(value));
  }
}

}  // namespace lazycode::ai::protocols::utils::media_input
