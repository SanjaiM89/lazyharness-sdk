#include "schema/filesystem.hpp"

namespace lazycode::schema::filesystem {

std::string_view toString(EntryType value) { return value == EntryType::file ? "file" : "directory"; }

namespace events {

using event::field;

const event::Definition &Changed() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "filesystem.changed",
      .schema = {field<std::string>("file"), field<std::string>("event")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Changed()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::filesystem

namespace lazycode::schema {
namespace fs = filesystem;

fs::EntryType Codec<fs::EntryType>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "file") return fs::EntryType::file;
  if (text == "directory") return fs::EntryType::directory;
  detail::mismatch("an entry type", value);
}

Json Codec<fs::EntryType>::encode(fs::EntryType value) { return std::string(fs::toString(value)); }

fs::Entry Codec<fs::Entry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  fs::Entry out;
  out.path = fields.required<std::string>("path");
  const std::string type = fields.required<std::string>("type");
  if (type == "file") {
    out.type = fs::EntryType::file;
  } else if (type == "directory") {
    out.type = fs::EntryType::directory;
  } else {
    fields.fail("type", "unknown entry type");
  }
  return out;
}

Json Codec<fs::Entry>::encode(const fs::Entry &value) {
  Json out = Json::object();
  out["path"] = value.path;
  out["type"] = fs::toString(value.type);
  return out;
}

fs::Submatch Codec<fs::Submatch>::decode(const Json &value) {
  ObjectDecoder fields(value);
  fs::Submatch out;
  out.text = fields.required<std::string>("text");
  out.start = fields.required<int64_t>("start");
  if (out.start < 0) fields.fail("start", "expected a non-negative integer");
  out.end = fields.required<int64_t>("end");
  if (out.end < 0) fields.fail("end", "expected a non-negative integer");
  return out;
}

Json Codec<fs::Submatch>::encode(const fs::Submatch &value) {
  Json out = Json::object();
  out["text"] = value.text;
  out["start"] = value.start;
  out["end"] = value.end;
  return out;
}

fs::Match Codec<fs::Match>::decode(const Json &value) {
  ObjectDecoder fields(value);
  fs::Match out;
  out.entry = fields.required<fs::Entry>("entry");
  out.line = fields.required<int64_t>("line");
  if (out.line <= 0) fields.fail("line", "expected a positive integer");
  out.offset = fields.required<int64_t>("offset");
  if (out.offset < 0) fields.fail("offset", "expected a non-negative integer");
  out.text = fields.required<std::string>("text");
  out.submatches = fields.required<std::vector<fs::Submatch>>("submatches");
  return out;
}

Json Codec<fs::Match>::encode(const fs::Match &value) {
  Json out = Json::object();
  out["entry"] = encodeValue(value.entry);
  out["line"] = value.line;
  out["offset"] = value.offset;
  out["text"] = value.text;
  out["submatches"] = encodeValue(value.submatches);
  return out;
}

fs::FindInput Codec<fs::FindInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  fs::FindInput out;
  out.query = fields.required<std::string>("query");
  out.type = fields.optional<fs::EntryType>("type");
  out.limit = fields.optional<int64_t>("limit");
  if (out.limit && *out.limit <= 0) fields.fail("limit", "expected a positive integer");
  return out;
}

Json Codec<fs::FindInput>::encode(const fs::FindInput &value) {
  Json out = Json::object();
  out["query"] = value.query;
  put(out, "type", value.type);
  put(out, "limit", value.limit);
  return out;
}

fs::Write Codec<fs::Write>::decode(const Json &value) {
  ObjectDecoder fields(value);
  fs::Write out;
  out.path = fields.required<std::string>("path");
  return out;
}

Json Codec<fs::Write>::encode(const fs::Write &value) {
  Json out = Json::object();
  out["path"] = value.path;
  return out;
}

}  // namespace lazycode::schema
