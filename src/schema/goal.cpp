#include "schema/goal.hpp"

namespace lazycode::schema::goal {

std::string_view toString(Status value) {
  switch (value) {
    case Status::active: return "active";
    case Status::paused: return "paused";
    case Status::complete: return "complete";
  }
  return "active";
}

std::optional<Status> statusFromString(std::string_view value) {
  if (value == "active") return Status::active;
  if (value == "paused") return Status::paused;
  if (value == "complete") return Status::complete;
  return std::nullopt;
}

namespace {

Json stateJsonSchema() {
  const Json number = Json{{"type", "number"}};
  return Json{
      {"type", "object"},
      {"properties",
       {{"id", {{"type", "string"}}},
        {"objective", {{"type", "string"}}},
        {"status", {{"type", "string"}, {"enum", {"active", "paused", "complete"}}}},
        {"reason", {{"type", "string"}}},
        {"rounds", number},
        {"maxRounds", number},
        {"stalls", number},
        {"boot", {{"type", "string"}}},
        {"updatedAt", number}}},
      {"required", {"id", "objective", "status", "rounds", "maxRounds", "boot", "updatedAt"}},
  };
}

}  // namespace

const rpc::Definition &definition() {
  static const rpc::Definition value = rpc::define(rpc::Definition{
      .id = "opencode.goal",
      .methods =
          {
              {"get",
               rpc::Method{
                   .input = Json{{"type", "object"},
                                 {"properties", {{"sessionID", {{"type", "string"}}}}},
                                 {"required", {"sessionID"}}},
                   .output = Json{{"type", "object"},
                                  {"properties", {{"goal", Json{{"anyOf", {Json{{"type", "null"}}, stateJsonSchema()}}}}}}},
                   .errors = std::nullopt,
               }},
          },
      .events =
          {
              {"changed",
               rpc::EventDefinition{
                   .schema = Json{{"type", "object"},
                                  {"properties",
                                   {{"sessionID", {{"type", "string"}}},
                                    {"goal", Json{{"anyOf", {Json{{"type", "null"}}, stateJsonSchema()}}}}}},
                                  {"required", {"sessionID", "goal"}}},
               }},
          },
  });
  return value;
}

}  // namespace lazycode::schema::goal

namespace lazycode::schema {
namespace goal_ns = goal;

goal_ns::Status Codec<goal_ns::Status>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = goal_ns::statusFromString(text);
  if (!parsed) detail::mismatch("a goal status", value);
  return *parsed;
}

Json Codec<goal_ns::Status>::encode(goal_ns::Status value) { return std::string(goal_ns::toString(value)); }

goal_ns::State Codec<goal_ns::State>::decode(const Json &value) {
  ObjectDecoder fields(value);
  goal_ns::State out;
  out.id = fields.required<std::string>("id");
  out.objective = fields.required<std::string>("objective");
  out.status = fields.required<goal_ns::Status>("status");
  out.reason = fields.optional<std::string>("reason");
  out.rounds = fields.required<double>("rounds");
  out.maxRounds = fields.required<double>("maxRounds");
  out.stalls = fields.optional<double>("stalls");
  out.boot = fields.required<std::string>("boot");
  out.updatedAt = fields.required<double>("updatedAt");
  return out;
}

Json Codec<goal_ns::State>::encode(const goal_ns::State &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["objective"] = value.objective;
  out["status"] = goal_ns::toString(value.status);
  put(out, "reason", value.reason);
  out["rounds"] = value.rounds;
  out["maxRounds"] = value.maxRounds;
  put(out, "stalls", value.stalls);
  out["boot"] = value.boot;
  out["updatedAt"] = value.updatedAt;
  return out;
}

goal_ns::GetInput Codec<goal_ns::GetInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  goal_ns::GetInput out;
  out.sessionID = fields.required<std::string>("sessionID");
  return out;
}

Json Codec<goal_ns::GetInput>::encode(const goal_ns::GetInput &value) {
  return Json{{"sessionID", value.sessionID}};
}

goal_ns::ChangedEvent Codec<goal_ns::ChangedEvent>::decode(const Json &value) {
  ObjectDecoder fields(value);
  goal_ns::ChangedEvent out;
  out.sessionID = fields.required<std::string>("sessionID");
  out.goal = fields.nullable<goal_ns::State>("goal");
  return out;
}

Json Codec<goal_ns::ChangedEvent>::encode(const goal_ns::ChangedEvent &value) {
  Json out = Json::object();
  out["sessionID"] = value.sessionID;
  out["goal"] = value.goal ? encodeValue(*value.goal) : Json(nullptr);
  return out;
}

}  // namespace lazycode::schema
