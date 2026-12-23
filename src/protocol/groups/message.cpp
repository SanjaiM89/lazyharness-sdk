#include "protocol/groups/message.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace lazycode::protocol::groups {

const std::vector<std::string> &messageTypes() {
  static const std::vector<std::string> types = {
      "agent-switched", "model-switched", "location-switched", "user",  "synthetic", "system",
      "skill",          "shell",          "assistant",         "compaction", "idle",
  };
  return types;
}

Group makeMessageGroup() {
  Group group{"server.message", "session", "Experimental message routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/message",
      .operationId = "session.message.list",
      .summary = "Get session messages",
      .description = "List a session's messages, optionally filtered by type. Follow cursor.next or "
                     "cursor.previous with the same type filter. Items still in the inbox aren't included.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .query = {QueryParameter{"limit", "int (1..200)", std::nullopt, false,
                               "Maximum number of messages to return. When omitted, the endpoint returns its "
                               "default page size."},
                QueryParameter{"order", "\"asc\" | \"desc\"", std::nullopt, false,
                               "Message order for the first page. Use desc for newest first or asc for oldest "
                               "first."},
                QueryParameter{"cursor", "string", std::nullopt, false,
                               "Opaque pagination cursor returned as cursor.previous or cursor.next in the "
                               "previous response. Do not combine with order."},
                QueryParameter{"type", "SessionMessage.Type", std::nullopt, false,
                               "Filter by message type before pagination. When omitted, all message types are "
                               "returned. Pass the same type when following cursors."}},
      .success = "SessionMessagesResponse",
      .errors = {"InvalidCursorError", "SessionNotFoundError", "UnknownError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::SessionMessagesQuery;

SessionMessagesQuery Codec<SessionMessagesQuery>::decode(const Json &value) {
  ObjectDecoder fields(value);
  SessionMessagesQuery out;
  if (fields.has("limit")) out.limit = fields.required<int>("limit");
  if (out.limit && (*out.limit < 1 || *out.limit > 200)) fields.fail("limit", "expected an integer from 1 to 200");
  out.order = fields.optional<std::string>("order");
  if (out.order && *out.order != "asc" && *out.order != "desc") fields.fail("order", "expected asc or desc");
  out.cursor = fields.optional<std::string>("cursor");
  out.type = fields.optional<std::string>("type");
  if (out.type) {
    const auto &types = lazycode::protocol::groups::messageTypes();
    if (std::find(types.begin(), types.end(), *out.type) == types.end()) fields.fail("type", "unknown message type");
  }
  return out;
}

Json Codec<SessionMessagesQuery>::encode(const SessionMessagesQuery &value) {
  Json out = Json::object();
  put(out, "limit", value.limit);
  put(out, "order", value.order);
  put(out, "cursor", value.cursor);
  put(out, "type", value.type);
  return out;
}

}  // namespace lazycode::schema
