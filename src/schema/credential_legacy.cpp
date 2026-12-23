#include "schema/credential_legacy.hpp"

#include "schema/form.hpp"

namespace lazycode::schema::credential_legacy {
namespace {

credential::Key decodeLegacyKey(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type != "key") fields.fail("type", "expected \"key\"");
  credential::Key out;
  out.key = fields.required<std::string>("key");
  out.metadata = fields.optional<credential::Metadata>("metadata");
  const auto configuration = fields.optional<form::Answer>("configuration");
  if (configuration) {
    credential::Metadata merged = out.metadata.value_or(credential::Metadata{});
    for (const auto &[name, answer] : *configuration) merged[name] = encodeValue(answer);
    out.metadata = std::move(merged);
  }
  return out;
}

}  // namespace

Result<credential::Value, DecodeError> decodeValue(const Json &value) {
  if (const auto oauth = decode<credential::OAuth>(value)) return Result<credential::Value, DecodeError>::ok(*oauth);
  try {
    return Result<credential::Value, DecodeError>::ok(decodeLegacyKey(value));
  } catch (const DecodeFailure &) {
  }
  if (const auto external = decode<credential::External>(value))
    return Result<credential::Value, DecodeError>::ok(*external);
  return Result<credential::Value, DecodeError>::err(DecodeError{{Issue{"", "no credential value alternative matched"}}});
}

Result<credential::Entry, DecodeError> decodeEntry(const Json &value) {
  try {
    ObjectDecoder fields(value);
    credential::Entry out;
    out.id = fields.required<std::string>("id");
    out.integrationID = fields.required<std::string>("integrationID");
    out.label = fields.required<std::string>("label");
    out.active = fields.required<bool>("active");
    if (!fields.has("value")) fields.fail("value", "missing required property");
    const auto decoded = decodeValue(fields.value().at("value"));
    if (!decoded) {
      DecodeError error = decoded.error();
      for (auto &issue : error.issues) issue.path = issue.path.empty() ? "value" : "value." + issue.path;
      return Result<credential::Entry, DecodeError>::err(error);
    }
    out.value = *decoded;
    return Result<credential::Entry, DecodeError>::ok(out);
  } catch (const DecodeFailure &failure) {
    return Result<credential::Entry, DecodeError>::err(failure.error);
  }
}

}  // namespace lazycode::schema::credential_legacy
