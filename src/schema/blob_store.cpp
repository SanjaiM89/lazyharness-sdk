#include "schema/blob_store.hpp"

#include <cctype>
#include <regex>

#include <nlohmann/json.hpp>

#include "schema/identifier.hpp"
#include "util/encode.hpp"

namespace lazycode::schema::blob_store {
namespace {

bool isHexLower(char value) { return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f'); }

bool isBase62(char value) {
  return std::isalnum(static_cast<unsigned char>(value)) != 0;
}

}  // namespace

bool isValidID(std::string_view value) {
  if (!value.starts_with("blob_") || value.size() != 5 + 12 + 14) return false;
  for (size_t index = 5; index < 17; index++) {
    if (!isHexLower(value[index])) return false;
  }
  for (size_t index = 17; index < value.size(); index++) {
    if (!isBase62(value[index])) return false;
  }
  return true;
}

ID createID() { return "blob_" + identifier::descending(); }

std::string_view toString(Kind value) {
  switch (value) {
    case Kind::image: return "image";
    case Kind::video: return "video";
    case Kind::audio: return "audio";
    case Kind::file: return "file";
  }
  return "file";
}

std::string_view toString(Direction value) { return value == Direction::previous ? "previous" : "next"; }

ListCursor makeListCursor(const ListAnchor &input) {
  nlohmann::ordered_json anchor = nlohmann::ordered_json::object();
  if (input.sessionID) anchor["sessionID"] = *input.sessionID;
  if (input.mime) anchor["mime"] = *input.mime;
  anchor["time"] = input.time;
  anchor["id"] = input.id;
  anchor["direction"] = toString(input.direction);
  return util::base64Encode(anchor.dump());
}

Result<ListAnchor, std::string> parseListCursor(std::string_view input) {
  std::string text;
  try {
    text = util::base64Decode(input);
  } catch (const std::invalid_argument &) {
    return Result<ListAnchor, std::string>::err("Invalid cursor");
  }
  const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object()) return Result<ListAnchor, std::string>::err("Invalid cursor");
  const auto anchor = decode<ListAnchor>(parsed);
  if (!anchor) return Result<ListAnchor, std::string>::err("Invalid cursor");
  return Result<ListAnchor, std::string>::ok(*anchor);
}

}  // namespace lazycode::schema::blob_store

namespace lazycode::schema {
namespace blob = blob_store;

blob::Size Codec<blob::Size>::decode(const Json &value) {
  ObjectDecoder fields(value);
  blob::Size out;
  out.width = fields.required<double>("width");
  out.height = fields.required<double>("height");
  return out;
}

Json Codec<blob::Size>::encode(const blob::Size &value) {
  Json out = Json::object();
  out["width"] = value.width;
  out["height"] = value.height;
  return out;
}

blob::Info Codec<blob::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  blob::Info out;
  const std::string type = fields.required<std::string>("type");
  if (type == "image") {
    out.type = blob::Kind::image;
  } else if (type == "video") {
    out.type = blob::Kind::video;
  } else if (type == "audio") {
    out.type = blob::Kind::audio;
  } else if (type == "file") {
    out.type = blob::Kind::file;
  } else {
    fields.fail("type", "unknown blob type");
  }
  out.id = fields.required<std::string>("id");
  if (!blob::isValidID(out.id)) fields.fail("id", "expected a blob id");
  const auto sessionID = fields.optional<std::string>("sessionID");
  if (sessionID) {
    if (!session_id::isValid(*sessionID)) fields.fail("sessionID", "expected a ses session id");
    out.sessionID = *sessionID;
  }
  out.mime = fields.required<std::string>("mime");
  out.bytes = fields.required<double>("bytes");
  out.name = fields.optional<std::string>("name");
  out.metadata = fields.optional<blob::Metadata>("metadata");
  out.time = fields.required<blob::Time>("time");
  if (out.type == blob::Kind::image || out.type == blob::Kind::video) out.size = fields.optional<blob::Size>("size");
  if (out.type == blob::Kind::video || out.type == blob::Kind::audio) out.durationMs = fields.optional<double>("durationMs");
  return out;
}

Json Codec<blob::Info>::encode(const blob::Info &value) {
  Json out = Json::object();
  out["type"] = blob::toString(value.type);
  out["id"] = value.id;
  put(out, "sessionID", value.sessionID);
  out["mime"] = value.mime;
  out["bytes"] = value.bytes;
  put(out, "name", value.name);
  put(out, "metadata", value.metadata);
  out["time"] = encodeValue(value.time);
  if (value.type == blob::Kind::image || value.type == blob::Kind::video) put(out, "size", value.size);
  if (value.type == blob::Kind::video || value.type == blob::Kind::audio) put(out, "durationMs", value.durationMs);
  return out;
}

blob::Time Codec<blob::Time>::decode(const Json &value) {
  ObjectDecoder fields(value);
  blob::Time out;
  out.created = fields.required<double>("created");
  out.updated = fields.required<double>("updated");
  return out;
}

Json Codec<blob::Time>::encode(const blob::Time &value) {
  Json out = Json::object();
  out["created"] = value.created;
  out["updated"] = value.updated;
  return out;
}

blob::ListAnchor Codec<blob::ListAnchor>::decode(const Json &value) {
  ObjectDecoder fields(value);
  blob::ListAnchor out;
  const auto sessionID = fields.optional<std::string>("sessionID");
  if (sessionID) {
    if (!session_id::isValid(*sessionID)) fields.fail("sessionID", "expected a ses session id");
    out.sessionID = *sessionID;
  }
  out.mime = fields.optional<std::string>("mime");
  out.time = fields.required<double>("time");
  out.id = fields.required<std::string>("id");
  if (!blob::isValidID(out.id)) fields.fail("id", "expected a blob id");
  const std::string direction = fields.required<std::string>("direction");
  if (direction == "previous") {
    out.direction = blob::Direction::previous;
  } else if (direction == "next") {
    out.direction = blob::Direction::next;
  } else {
    fields.fail("direction", "unknown direction");
  }
  return out;
}

}  // namespace lazycode::schema
