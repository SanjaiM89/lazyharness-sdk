#include "schema/instruction_entry.hpp"

namespace lazycode::schema::instruction_entry {

bool isValidKey(std::string_view value) {
  // ^[a-z0-9][a-z0-9._-]*$
  if (value.empty()) return false;
  const auto valid = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
  };
  const char first = value[0];
  if (!((first >= 'a' && first <= 'z') || (first >= '0' && first <= '9'))) return false;
  for (const char c : value) {
    if (!valid(c)) return false;
  }
  return true;
}

}  // namespace lazycode::schema::instruction_entry

namespace lazycode::schema {

instruction_entry::Info Codec<instruction_entry::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  instruction_entry::Info info;
  info.key = fields.required<std::string>("key");
  if (!instruction_entry::isValidKey(info.key)) fields.fail("key", "invalid instruction entry key");
  info.value = fields.required<Json>("value");
  return info;
}

Json Codec<instruction_entry::Info>::encode(const instruction_entry::Info &value) {
  Json out = Json::object();
  put(out, "key", value.key);
  putJson(out, "value", value.value);
  return out;
}

instruction_entry::SnapshotEntry Codec<instruction_entry::SnapshotEntry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  instruction_entry::SnapshotEntry entry;
  entry.key = fields.required<std::string>("key");
  if (!instruction_entry::isValidKey(entry.key)) fields.fail("key", "invalid instruction entry key");
  entry.value = fields.required<Json>("value");
  entry.removed = fields.required<bool>("removed");
  return entry;
}

Json Codec<instruction_entry::SnapshotEntry>::encode(const instruction_entry::SnapshotEntry &value) {
  Json out = Json::object();
  put(out, "key", value.key);
  putJson(out, "value", value.value);
  put(out, "removed", value.removed);
  return out;
}

}  // namespace lazycode::schema
