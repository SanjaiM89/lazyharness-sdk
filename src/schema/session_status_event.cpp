#include "schema/session_status_event.hpp"

namespace lazycode::schema {
namespace sess_status = session_status_event;

sess_status::Info Codec<sess_status::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "idle") return sess_status::Idle{};
  if (type == "busy") return sess_status::Busy{};
  if (type == "retry") {
    sess_status::Retry out;
    out.attempt = fields.required<int64_t>("attempt");
    if (out.attempt < 0) fields.fail("attempt", "expected a non-negative integer");
    out.message = fields.required<std::string>("message");
    if (fields.has("action")) {
      ObjectDecoder actionFields(fields.value().at("action"));
      sess_status::Action action;
      action.reason = actionFields.required<std::string>("reason");
      action.provider = actionFields.required<std::string>("provider");
      action.title = actionFields.required<std::string>("title");
      action.message = actionFields.required<std::string>("message");
      action.label = actionFields.required<std::string>("label");
      action.link = actionFields.optional<std::string>("link");
      out.action = std::move(action);
    }
    out.next = fields.required<int64_t>("next");
    if (out.next < 0) fields.fail("next", "expected a non-negative integer");
    return out;
  }
  fields.fail("type", "unknown session status");
}

Json Codec<sess_status::Info>::encode(const sess_status::Info &value) {
  return std::visit(
      [](const auto &status) {
        using T = std::decay_t<decltype(status)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, sess_status::Idle>) {
          out["type"] = "idle";
        } else if constexpr (std::is_same_v<T, sess_status::Busy>) {
          out["type"] = "busy";
        } else {
          out["type"] = "retry";
          out["attempt"] = status.attempt;
          out["message"] = status.message;
          if (status.action) {
            Json action = Json::object();
            action["reason"] = status.action->reason;
            action["provider"] = status.action->provider;
            action["title"] = status.action->title;
            action["message"] = status.action->message;
            action["label"] = status.action->label;
            put(action, "link", status.action->link);
            out["action"] = std::move(action);
          }
          out["next"] = status.next;
        }
        return out;
      },
      value);
}

}  // namespace lazycode::schema

namespace lazycode::schema::session_status_event::events {

const event::Definition &Status() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "session.status",
      .identifier = "SessionStatusUpdated",
      .schema = {event::field<std::string>("sessionID"), event::field<Info>("status")},
  });
  return definition;
}

const event::Definition &IdleEvent() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "session.idle",
      .schema = {event::field<std::string>("sessionID")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Status(), IdleEvent()});
  return definitions;
}

}  // namespace lazycode::schema::session_status_event::events
