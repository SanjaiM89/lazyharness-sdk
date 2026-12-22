#include "schema/websearch.hpp"

namespace lazycode::schema::websearch {

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "websearch.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::websearch

namespace lazycode::schema {
namespace ws = websearch;

ws::Provider Codec<ws::Provider>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ws::Provider out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  return out;
}

Json Codec<ws::Provider>::encode(const ws::Provider &value) {
  return Json{{"id", value.id}, {"name", value.name}};
}

ws::Input Codec<ws::Input>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ws::Input out;
  out.query = fields.required<std::string>("query");
  out.providerID = fields.optional<std::string>("providerID");
  return out;
}

Json Codec<ws::Input>::encode(const ws::Input &value) {
  Json out = Json::object();
  out["query"] = value.query;
  put(out, "providerID", value.providerID);
  return out;
}

ws::Result Codec<ws::Result>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ws::Result out;
  out.url = fields.required<std::string>("url");
  out.title = fields.optional<std::string>("title");
  out.content = fields.optional<std::string>("content");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.published = timeFields.optional<double>("published");
  return out;
}

Json Codec<ws::Result>::encode(const ws::Result &value) {
  Json out = Json::object();
  out["url"] = value.url;
  put(out, "title", value.title);
  put(out, "content", value.content);
  Json time = Json::object();
  put(time, "published", value.time.published);
  out["time"] = std::move(time);
  return out;
}

ws::Response Codec<ws::Response>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ws::Response out;
  out.providerID = fields.required<std::string>("providerID");
  out.results = fields.required<std::vector<ws::Result>>("results");
  return out;
}

Json Codec<ws::Response>::encode(const ws::Response &value) {
  Json out = Json::object();
  out["providerID"] = value.providerID;
  out["results"] = encodeValue(value.results);
  return out;
}

}  // namespace lazycode::schema
