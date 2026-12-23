#include "schema/session.hpp"

#include <stdexcept>

#include "util/encode.hpp"

namespace lazycode::schema::session {

std::string_view toString(Outcome value) {
  switch (value) {
    case Outcome::succeeded: return "succeeded";
    case Outcome::failed: return "failed";
    case Outcome::interrupted: return "interrupted";
  }
  return "succeeded";
}

std::string_view toString(Direction value) { return value == Direction::previous ? "previous" : "next"; }

ListCursor makeListCursor(const ListCursorInput &input) {
  return util::base64Encode(encodeValue(input).dump());
}

Result<ListCursorInput, std::string> parseListCursor(std::string_view input) {
  std::string text;
  try {
    text = util::base64Decode(input);
  } catch (const std::invalid_argument &) {
    return Result<ListCursorInput, std::string>::err("Invalid cursor");
  }
  const Json parsed = Json::parse(text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object()) return Result<ListCursorInput, std::string>::err("Invalid cursor");
  const auto decoded = decode<ListCursorInput>(parsed);
  if (!decoded) return Result<ListCursorInput, std::string>::err("Invalid cursor");
  return Result<ListCursorInput, std::string>::ok(*decoded);
}

}  // namespace lazycode::schema::session

namespace lazycode::schema {
namespace sess = session;

namespace {

void requireSessionID(ObjectDecoder &fields, std::string_view key, const std::string &value) {
  if (!session_id::isValid(value)) fields.fail(key, "expected a ses session id");
}

sess::ListFilterFields decodeFilterFields(ObjectDecoder &fields) {
  sess::ListFilterFields out;
  out.order = fields.optional<sess::Order>("order");
  out.search = fields.optional<std::string>("search");
  if (fields.has("parentID")) {
    const Json &raw = fields.value().at("parentID");
    if (!raw.is_string()) fields.fail("parentID", "expected string");
    const std::string text = raw.get<std::string>();
    if (text == "null") {
      out.parentID.emplace();
    } else {
      requireSessionID(fields, "parentID", text);
      out.parentID = text;
    }
  }
  if (fields.has("archived")) {
    const Json &raw = fields.value().at("archived");
    if (!raw.is_string()) fields.fail("archived", "expected string");
    const std::string text = raw.get<std::string>();
    if (text == "true") {
      out.archived = true;
    } else if (text == "false") {
      out.archived = false;
    } else {
      fields.fail("archived", "expected \"true\" or \"false\"");
    }
  }
  return out;
}

void encodeFilterFields(Json &out, const sess::ListFilterFields &value) {
  put(out, "order", value.order);
  put(out, "search", value.search);
  if (value.parentID) out["parentID"] = value.parentID->has_value() ? Json(**value.parentID) : Json("null");
  if (value.archived) out["archived"] = *value.archived ? "true" : "false";
}

}  // namespace

sess::Outcome Codec<sess::Outcome>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "succeeded") return sess::Outcome::succeeded;
  if (text == "failed") return sess::Outcome::failed;
  if (text == "interrupted") return sess::Outcome::interrupted;
  detail::mismatch("a session outcome", value);
}

Json Codec<sess::Outcome>::encode(sess::Outcome value) { return std::string(sess::toString(value)); }

sess::Direction Codec<sess::Direction>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "previous") return sess::Direction::previous;
  if (text == "next") return sess::Direction::next;
  detail::mismatch("a direction", value);
}

Json Codec<sess::Direction>::encode(sess::Direction value) { return std::string(sess::toString(value)); }

sess::Info Codec<sess::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sess::Info out;
  out.id = fields.required<std::string>("id");
  requireSessionID(fields, "id", out.id);
  out.parentID = fields.optional<std::string>("parentID");
  if (out.parentID) requireSessionID(fields, "parentID", *out.parentID);
  if (fields.has("fork")) {
    ObjectDecoder forkFields(fields.value().at("fork"), "fork");
    sess::Fork fork;
    fork.sessionID = forkFields.required<std::string>("sessionID");
    requireSessionID(forkFields, "sessionID", fork.sessionID);
    fork.boundary = forkFields.required<sess::ForkBoundary>("boundary");
    out.fork = std::move(fork);
  }
  out.projectID = fields.required<std::string>("projectID");
  out.agent = fields.optional<std::string>("agent");
  out.model = fields.optional<model::Ref>("model");
  out.cost = fields.required<double>("cost");
  out.tokens = fields.required<token_usage::Info>("tokens");
  out.outcome = fields.optional<sess::Outcome>("outcome");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  ObjectDecoder timeFields(fields.value().at("time"), "time");
  out.time.created = timeFields.required<double>("created");
  out.time.updated = timeFields.required<double>("updated");
  out.time.busy = timeFields.optional<double>("busy");
  out.time.idle = timeFields.optional<double>("idle");
  out.time.viewed = timeFields.optional<double>("viewed");
  out.time.archived = timeFields.optional<double>("archived");
  out.title = fields.optional<std::string>("title");
  out.location = fields.required<location::Ref>("location");
  out.subpath = fields.optional<std::string>("subpath");
  out.metadata = fields.optional<sess::Metadata>("metadata");
  out.permissions = fields.optional<permission::Ruleset>("permissions");
  out.revert = fields.optional<session_revert::Revert>("revert");
  return out;
}

Json Codec<sess::Info>::encode(const sess::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  put(out, "parentID", value.parentID);
  if (value.fork) {
    out["fork"] = Json{{"sessionID", value.fork->sessionID}, {"boundary", encodeValue(value.fork->boundary)}};
  }
  out["projectID"] = value.projectID;
  put(out, "agent", value.agent);
  if (value.model) out["model"] = encodeValue(*value.model);
  out["cost"] = value.cost;
  out["tokens"] = encodeValue(value.tokens);
  put(out, "outcome", value.outcome);
  Json time = Json{{"created", value.time.created}, {"updated", value.time.updated}};
  put(time, "busy", value.time.busy);
  put(time, "idle", value.time.idle);
  put(time, "viewed", value.time.viewed);
  put(time, "archived", value.time.archived);
  out["time"] = std::move(time);
  put(out, "title", value.title);
  out["location"] = encodeValue(value.location);
  put(out, "subpath", value.subpath);
  put(out, "metadata", value.metadata);
  put(out, "permissions", value.permissions);
  if (value.revert) out["revert"] = encodeValue(*value.revert);
  return out;
}

sess::ListAnchor Codec<sess::ListAnchor>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sess::ListAnchor out;
  out.id = fields.required<std::string>("id");
  requireSessionID(fields, "id", out.id);
  out.time = fields.required<double>("time");
  out.direction = fields.required<sess::Direction>("direction");
  return out;
}

Json Codec<sess::ListAnchor>::encode(const sess::ListAnchor &value) {
  return Json{{"id", value.id}, {"time", value.time}, {"direction", sess::toString(value.direction)}};
}

sess::ListFilter Codec<sess::ListFilter>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sess::ListFilter out;
  out.filter = decodeFilterFields(fields);
  out.directory = fields.optional<std::string>("directory");
  out.project = fields.optional<std::string>("project");
  out.subpath = fields.optional<std::string>("subpath");
  return out;
}

Json Codec<sess::ListFilter>::encode(const sess::ListFilter &value) {
  Json out = Json::object();
  encodeFilterFields(out, value.filter);
  put(out, "directory", value.directory);
  put(out, "project", value.project);
  put(out, "subpath", value.subpath);
  return out;
}

sess::ListCursorDirectory Codec<sess::ListCursorDirectory>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sess::ListCursorDirectory out;
  out.filter = decodeFilterFields(fields);
  out.directory = fields.required<std::string>("directory");
  out.anchor = fields.required<sess::ListAnchor>("anchor");
  return out;
}

Json Codec<sess::ListCursorDirectory>::encode(const sess::ListCursorDirectory &value) {
  Json out = Json::object();
  encodeFilterFields(out, value.filter);
  out["directory"] = value.directory;
  out["anchor"] = encodeValue(value.anchor);
  return out;
}

sess::ListCursorProject Codec<sess::ListCursorProject>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sess::ListCursorProject out;
  out.filter = decodeFilterFields(fields);
  out.project = fields.required<std::string>("project");
  out.subpath = fields.optional<std::string>("subpath");
  out.anchor = fields.required<sess::ListAnchor>("anchor");
  return out;
}

Json Codec<sess::ListCursorProject>::encode(const sess::ListCursorProject &value) {
  Json out = Json::object();
  encodeFilterFields(out, value.filter);
  out["project"] = value.project;
  put(out, "subpath", value.subpath);
  out["anchor"] = encodeValue(value.anchor);
  return out;
}

sess::ListCursorPlain Codec<sess::ListCursorPlain>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sess::ListCursorPlain out;
  out.filter = decodeFilterFields(fields);
  out.anchor = fields.required<sess::ListAnchor>("anchor");
  return out;
}

Json Codec<sess::ListCursorPlain>::encode(const sess::ListCursorPlain &value) {
  Json out = Json::object();
  encodeFilterFields(out, value.filter);
  out["anchor"] = encodeValue(value.anchor);
  return out;
}

}  // namespace lazycode::schema
