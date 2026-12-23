#include "schema/session_asset.hpp"

namespace lazycode::schema::session_asset {

std::string_view toString(Type value) {
  switch (value) {
    case Type::image: return "image";
    case Type::video: return "video";
    case Type::audio: return "audio";
    case Type::document: return "document";
  }
  return "image";
}

std::string_view toString(Source value) {
  switch (value) {
    case Source::user: return "user";
    case Source::tool: return "tool";
    case Source::generated: return "generated";
    case Source::reply: return "reply";
    case Source::written: return "written";
  }
  return "user";
}

std::string_view toString(Order value) { return value == Order::asc ? "asc" : "desc"; }

bool isValidListCursor(std::string_view value) {
  const size_t dot = value.find('.');
  if (dot == std::string_view::npos || dot == 0 || dot + 1 >= value.size()) return false;
  if (value.find('.', dot + 1) != std::string_view::npos) return false;
  for (const char letter : value) {
    if (letter != '.' && (letter < '0' || letter > '9')) return false;
  }
  return true;
}

namespace events {

using event::field;

const event::Definition &Added() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "session.asset.added",
      .schema = {field<std::string>("sessionID"), field<Info>("asset")},
  });
  return definition;
}

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "session.asset.updated",
      .schema = {field<std::string>("sessionID"), field<Info>("asset")},
  });
  return definition;
}

const event::Definition &Removed() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "session.asset.removed",
      .schema = {field<std::string>("sessionID"), field<std::string>("assetID")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Added(), Updated(), Removed()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::session_asset

namespace lazycode::schema {
namespace asset = session_asset;

asset::Type Codec<asset::Type>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "image") return asset::Type::image;
  if (text == "video") return asset::Type::video;
  if (text == "audio") return asset::Type::audio;
  if (text == "document") return asset::Type::document;
  detail::mismatch("an asset type", value);
}

Json Codec<asset::Type>::encode(asset::Type value) { return std::string(asset::toString(value)); }

asset::Source Codec<asset::Source>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "user") return asset::Source::user;
  if (text == "tool") return asset::Source::tool;
  if (text == "generated") return asset::Source::generated;
  if (text == "reply") return asset::Source::reply;
  if (text == "written") return asset::Source::written;
  detail::mismatch("an asset source", value);
}

Json Codec<asset::Source>::encode(asset::Source value) { return std::string(asset::toString(value)); }

asset::Info Codec<asset::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  asset::Info out;
  out.id = fields.required<std::string>("id");
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  out.messageID = fields.required<std::string>("messageID");
  if (!session_message::isValidID(out.messageID)) fields.fail("messageID", "expected a msg_ message id");
  out.callID = fields.optional<std::string>("callID");
  out.source = fields.required<asset::Source>("source");
  out.type = fields.required<asset::Type>("type");
  out.mime = fields.required<std::string>("mime");
  out.name = fields.optional<std::string>("name");
  out.key = fields.required<std::string>("key");
  const auto blobID = fields.optional<std::string>("blobID");
  if (blobID) {
    if (!blob_store::isValidID(*blobID)) fields.fail("blobID", "expected a blob id");
    out.blobID = *blobID;
  }
  out.path = fields.optional<std::string>("path");
  out.environmentID = fields.optional<std::string>("environmentID");
  out.bytes = fields.optional<double>("bytes");
  out.size = fields.optional<blob_store::Size>("size");
  out.durationMs = fields.optional<double>("durationMs");
  out.text = fields.optional<std::string>("text");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.created = timeFields.required<double>("created");
  out.time.updated = timeFields.required<double>("updated");
  return out;
}

Json Codec<asset::Info>::encode(const asset::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["sessionID"] = value.sessionID;
  out["messageID"] = value.messageID;
  put(out, "callID", value.callID);
  out["source"] = asset::toString(value.source);
  out["type"] = asset::toString(value.type);
  out["mime"] = value.mime;
  put(out, "name", value.name);
  out["key"] = value.key;
  put(out, "blobID", value.blobID);
  put(out, "path", value.path);
  put(out, "environmentID", value.environmentID);
  put(out, "bytes", value.bytes);
  put(out, "size", value.size);
  put(out, "durationMs", value.durationMs);
  put(out, "text", value.text);
  out["time"] = Json{{"created", value.time.created}, {"updated", value.time.updated}};
  return out;
}

asset::Order Codec<asset::Order>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "asc") return asset::Order::asc;
  if (text == "desc") return asset::Order::desc;
  detail::mismatch("an order", value);
}

Json Codec<asset::Order>::encode(asset::Order value) { return std::string(asset::toString(value)); }

asset::Counts Codec<asset::Counts>::decode(const Json &value) {
  ObjectDecoder fields(value);
  asset::Counts out;
  out.image = fields.required<double>("image");
  out.video = fields.required<double>("video");
  out.audio = fields.required<double>("audio");
  out.document = fields.required<double>("document");
  return out;
}

Json Codec<asset::Counts>::encode(const asset::Counts &value) {
  return Json{{"image", value.image}, {"video", value.video}, {"audio", value.audio}, {"document", value.document}};
}

}  // namespace lazycode::schema
