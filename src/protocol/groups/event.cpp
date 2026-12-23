#include "protocol/groups/event.hpp"

#include <map>
#include <string>
#include <vector>

#include "schema/event_manifest.hpp"
#include "schema/location.hpp"
#include "schema/space.hpp"

namespace lazycode::protocol::groups {

namespace {

using Json = lazycode::schema::Json;
using lazycode::schema::DecodeError;
using lazycode::schema::DecodeFailure;
using lazycode::schema::event::Definition;
using lazycode::schema::Issue;
using lazycode::Result;

Result<Json, DecodeError> failure(const std::string &path, const std::string &message) {
  return Result<Json, DecodeError>::err(DecodeError{{Issue{path, message}}});
}

const Definition &serverConnectedDefinition() {
  static const Definition definition = lazycode::schema::event::ephemeral(lazycode::schema::event::Input{
      .type = std::string(SERVER_CONNECTED),
      .identifier = "V2Event.server.connected",
      .schema = {lazycode::schema::event::optionalField<std::string>("stream")},
  });
  return definition;
}

std::vector<Definition> unionDefinitions() {
  std::vector<Definition> out = lazycode::schema::event_manifest::ServerDefinitions();
  for (const Definition &definition : lazycode::schema::space::events::Definitions()) out.push_back(definition);
  if (!lazycode::schema::event_manifest::isServer(SERVER_CONNECTED)) out.push_back(serverConnectedDefinition());
  return out;
}

const std::map<std::string, Definition> &unionMap() {
  static const std::map<std::string, Definition> definitions =
      lazycode::schema::event::latest(unionDefinitions());
  return definitions;
}

// rpc.<...>: a plugin RPC event with its own envelope instead of a definition.
Json decodeRpcEvent(const Json &value) {
  lazycode::schema::ObjectDecoder fields(value);
  Json out = Json::object();
  out["id"] = fields.required<std::string>("id");
  out["created"] = fields.required<double>("created");
  if (fields.has("metadata")) {
    const Json &metadata = fields.value()["metadata"];
    if (!metadata.is_object()) fields.fail("metadata", "expected object");
    out["metadata"] = metadata;
  }
  const std::string type = fields.required<std::string>("type");
  if (!type.starts_with("rpc.")) fields.fail("type", "expected an rpc type");
  out["type"] = type;
  out["location"] =
      lazycode::schema::encodeValue(fields.required<lazycode::schema::location::PublicRef>("location"));
  out["data"] = fields.required<Json>("data");
  if (!out["data"].is_object()) fields.fail("data", "expected object");
  return out;
}

Json encodeRpcEvent(const Json &value) {
  lazycode::schema::ObjectDecoder fields(value);
  Json out = Json::object();
  out["id"] = fields.required<std::string>("id");
  out["created"] = fields.required<double>("created");
  if (fields.has("metadata")) out["metadata"] = fields.value()["metadata"];
  const std::string type = fields.required<std::string>("type");
  if (!type.starts_with("rpc.")) fields.fail("type", "expected an rpc type");
  out["type"] = type;
  out["location"] =
      lazycode::schema::encodeValue(fields.required<lazycode::schema::location::PublicRef>("location"));
  out["data"] = fields.required<Json>("data");
  return out;
}

}  // namespace

std::vector<Definition> eventDefinitions() { return unionDefinitions(); }

bool isOpenCodeEvent(std::string_view type) {
  return type == SERVER_CONNECTED || lazycode::schema::event_manifest::isServer(type) || type.starts_with("rpc.");
}

Result<Json, DecodeError> decodeOpenCodeEvent(const Json &value) {
  if (!value.is_object()) return failure("", "expected object");
  const auto type = value.find("type");
  if (type == value.end() || !type->is_string()) return failure("type", "missing required property");
  const std::string name = type->get<std::string>();
  if (name.starts_with("rpc.")) {
    try {
      return Result<Json, DecodeError>::ok(decodeRpcEvent(value));
    } catch (const DecodeFailure &decoded) {
      return Result<Json, DecodeError>::err(decoded.error);
    }
  }
  const auto found = unionMap().find(name);
  if (found == unionMap().end()) return failure("type", "unknown event type");
  return found->second.decodePayload(value);
}

Json encodeOpenCodeEvent(const Json &value) {
  const std::string type = value.at("type").get<std::string>();
  if (type.starts_with("rpc.")) return encodeRpcEvent(value);
  const auto found = unionMap().find(type);
  if (found == unionMap().end()) throw DecodeFailure(DecodeError{{Issue{"type", "unknown event type"}}});
  return found->second.encodePayload(value);
}

Group makeEventGroup() {
  Group group{"server.event", "event", "Experimental event stream routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/event",
      .operationId = "event.subscribe",
      .summary = "Subscribe to events",
      .description = "Subscribe to native events and plugin RPC events across all server locations. Volatile "
                     "by contract: a slow consumer overflows and fails the stream, and events during "
                     "disconnection are missed.",
      .tags = {"event"},
      .query = {QueryParameter{"types", "EventSubscribeQuery", std::nullopt, false,
                               "Only send events of these types, plus the initial server.connected event. "
                               "When omitted, all events are sent."}},
      .success = "V2Event",
      .successContentType = "text/event-stream",
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::EventSubscribeQuery;

EventSubscribeQuery Codec<EventSubscribeQuery>::decode(const Json &value) {
  ObjectDecoder fields(value);
  EventSubscribeQuery out;
  if (fields.has("types")) {
    const Json &types = fields.value()["types"];
    if (types.is_string()) {
      out.types = std::vector<std::string>{types.get<std::string>()};
    } else if (types.is_array()) {
      out.types = fields.required<std::vector<std::string>>("types");
    } else {
      fields.fail("types", "expected a string or an array of strings");
    }
  }
  return out;
}

Json Codec<EventSubscribeQuery>::encode(const EventSubscribeQuery &value) {
  Json out = Json::object();
  put(out, "types", value.types);
  return out;
}

}  // namespace lazycode::schema
