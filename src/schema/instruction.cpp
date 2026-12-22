#include "schema/instruction.hpp"

namespace lazycode::schema::instruction {

bool isValidKey(std::string_view value) {
  // ^[a-z0-9][a-z0-9._-]*\/[a-z0-9][a-z0-9._/-]*$
  const size_t slash = value.find('/');
  if (slash == std::string_view::npos || slash == 0) return false;
  const auto startChar = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
  const auto tailChar = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
  };
  if (!startChar(value[0])) return false;
  for (size_t index = 1; index < slash; index++) {
    if (!tailChar(value[index])) return false;
  }
  if (slash + 1 >= value.size() || !startChar(value[slash + 1])) return false;
  for (size_t index = slash + 1; index < value.size(); index++) {
    if (!tailChar(value[index]) && value[index] != '/') return false;
  }
  return true;
}

bool isValidHash(std::string_view value) {
  if (value.size() != 64) return false;
  for (const char c : value) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

}  // namespace lazycode::schema::instruction

namespace lazycode::schema {

instruction::Values Codec<instruction::Values>::decode(const Json &value) {
  if (!value.is_object()) detail::mismatch("object", value);
  instruction::Values out;
  for (const auto &[key, item] : value.items()) {
    if (!instruction::isValidKey(key)) detail::mismatch("an instruction key", Json(key));
    const std::string hash = Codec<std::string>::decode(item);
    if (!instruction::isValidHash(hash)) detail::mismatch("an instruction hash", item);
    out.entries.emplace(key, hash);
  }
  return out;
}

Json Codec<instruction::Values>::encode(const instruction::Values &value) {
  Json out = Json::object();
  for (const auto &[key, hash] : value.entries) out[key] = hash;
  return out;
}

instruction::DeltaValue Codec<instruction::DeltaValue>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "removed") return instruction::DeltaValue{std::nullopt, true};
  if (!instruction::isValidHash(text)) detail::mismatch("an instruction hash or 'removed'", value);
  return instruction::DeltaValue{text, false};
}

Json Codec<instruction::DeltaValue>::encode(const instruction::DeltaValue &value) {
  if (value.removed) return "removed";
  return value.hash.value_or("");
}

}  // namespace lazycode::schema
