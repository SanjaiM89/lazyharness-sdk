#include "schema/integration.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::integration {

AttemptID createAttemptID() { return "con_" + identifier::ascending(); }

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "integration.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::integration

namespace lazycode::schema {
namespace integ = integration;

namespace {

template <class T>
T decodeMethod(const Json &value) {
  return decodeValue<T>(value);
}

}  // namespace

integ::AttemptTime Codec<integ::AttemptTime>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::AttemptTime out;
  out.created = fields.required<double>("created");
  out.expires = fields.required<double>("expires");
  return out;
}

Json Codec<integ::AttemptTime>::encode(const integ::AttemptTime &value) {
  Json out = Json::object();
  put(out, "created", value.created);
  put(out, "expires", value.expires);
  return out;
}

integ::OAuthMethod Codec<integ::OAuthMethod>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::OAuthMethod out;
  if (fields.required<std::string>("type") != "oauth") fields.fail("type", "expected oauth");
  out.id = fields.required<std::string>("id");
  out.label = fields.required<std::string>("label");
  out.form = fields.optional<form::Fields>("form");
  return out;
}

Json Codec<integ::OAuthMethod>::encode(const integ::OAuthMethod &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["type"] = "oauth";
  put(out, "label", value.label);
  put(out, "form", value.form);
  return out;
}

integ::CommandMethod Codec<integ::CommandMethod>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::CommandMethod out;
  if (fields.required<std::string>("type") != "command") fields.fail("type", "expected command");
  out.id = fields.required<std::string>("id");
  out.label = fields.required<std::string>("label");
  out.command = fields.required<std::vector<std::string>>("command");
  return out;
}

Json Codec<integ::CommandMethod>::encode(const integ::CommandMethod &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["type"] = "command";
  put(out, "label", value.label);
  put(out, "command", value.command);
  return out;
}

integ::KeyMethod Codec<integ::KeyMethod>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::KeyMethod out;
  if (fields.required<std::string>("type") != "key") fields.fail("type", "expected key");
  out.label = fields.optional<std::string>("label");
  out.form = fields.optional<form::Fields>("form");
  return out;
}

Json Codec<integ::KeyMethod>::encode(const integ::KeyMethod &value) {
  Json out = Json::object();
  out["type"] = "key";
  put(out, "label", value.label);
  put(out, "form", value.form);
  return out;
}

integ::ExternalMethod Codec<integ::ExternalMethod>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::ExternalMethod out;
  if (fields.required<std::string>("type") != "external") fields.fail("type", "expected external");
  out.id = fields.required<std::string>("id");
  out.label = fields.required<std::string>("label");
  out.form = fields.optional<form::Fields>("form");
  return out;
}

Json Codec<integ::ExternalMethod>::encode(const integ::ExternalMethod &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["type"] = "external";
  put(out, "label", value.label);
  put(out, "form", value.form);
  return out;
}

integ::EnvMethod Codec<integ::EnvMethod>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::EnvMethod out;
  if (fields.required<std::string>("type") != "env") fields.fail("type", "expected env");
  out.names = fields.required<std::vector<std::string>>("names");
  return out;
}

Json Codec<integ::EnvMethod>::encode(const integ::EnvMethod &value) {
  Json out = Json::object();
  out["type"] = "env";
  put(out, "names", value.names);
  return out;
}

integ::Method Codec<integ::Method>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "oauth") return decodeMethod<integ::OAuthMethod>(value);
  if (type == "command") return decodeMethod<integ::CommandMethod>(value);
  if (type == "key") return decodeMethod<integ::KeyMethod>(value);
  if (type == "external") return decodeMethod<integ::ExternalMethod>(value);
  if (type == "env") return decodeMethod<integ::EnvMethod>(value);
  fields.fail("type", "unknown method type");
}

Json Codec<integ::Method>::encode(const integ::Method &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

integ::Ref Codec<integ::Ref>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::Ref out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.metadata = fields.optional<integ::Metadata>("metadata");
  return out;
}

Json Codec<integ::Ref>::encode(const integ::Ref &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "name", value.name);
  put(out, "metadata", value.metadata);
  return out;
}

integ::Info Codec<integ::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::Info out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.metadata = fields.optional<integ::Metadata>("metadata");
  out.methods = fields.required<std::vector<integ::Method>>("methods");
  out.connections = fields.required<std::vector<connection::Info>>("connections");
  if (fields.has("experimental")) {
    const Json &experimental = fields.value()["experimental"];
    ObjectDecoder inner(experimental, "experimental");
    integ::Info::Experimental decoded;
    decoded.status = inner.optional<connection::Status>("status");
    out.experimental = decoded;
  }
  return out;
}

Json Codec<integ::Info>::encode(const integ::Info &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "name", value.name);
  put(out, "metadata", value.metadata);
  put(out, "methods", value.methods);
  put(out, "connections", value.connections);
  if (value.experimental) {
    Json experimental = Json::object();
    put(experimental, "status", value.experimental->status);
    out["experimental"] = experimental;
  }
  return out;
}

integ::Attempt Codec<integ::Attempt>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::Attempt out;
  out.attemptID = fields.required<std::string>("attemptID");
  out.url = fields.required<std::string>("url");
  out.instructions = fields.required<std::string>("instructions");
  out.mode = fields.required<std::string>("mode");
  if (out.mode != "auto" && out.mode != "code") fields.fail("mode", "expected auto or code");
  if (fields.has("paste")) {
    const bool paste = fields.required<bool>("paste");
    if (!paste) fields.fail("paste", "expected true");
    out.paste = paste;
  }
  out.notice = fields.optional<std::string>("notice");
  out.time = fields.required<integ::AttemptTime>("time");
  return out;
}

Json Codec<integ::Attempt>::encode(const integ::Attempt &value) {
  Json out = Json::object();
  put(out, "attemptID", value.attemptID);
  put(out, "url", value.url);
  put(out, "instructions", value.instructions);
  put(out, "mode", value.mode);
  put(out, "paste", value.paste);
  put(out, "notice", value.notice);
  put(out, "time", value.time);
  return out;
}

integ::AttemptStatus Codec<integ::AttemptStatus>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string status = fields.required<std::string>("status");
  if (status == "pending") return integ::AttemptPending{fields.required<integ::AttemptTime>("time")};
  if (status == "complete") return integ::AttemptComplete{fields.required<integ::AttemptTime>("time")};
  if (status == "failed") {
    const std::string message = fields.required<std::string>("message");
    return integ::AttemptFailed{message, fields.required<integ::AttemptTime>("time")};
  }
  if (status == "expired") return integ::AttemptExpired{fields.required<integ::AttemptTime>("time")};
  fields.fail("status", "unknown attempt status");
}

Json Codec<integ::AttemptStatus>::encode(const integ::AttemptStatus &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, integ::AttemptPending>) {
          out["status"] = "pending";
          put(out, "time", item.time);
        } else if constexpr (std::is_same_v<T, integ::AttemptComplete>) {
          out["status"] = "complete";
          put(out, "time", item.time);
        } else if constexpr (std::is_same_v<T, integ::AttemptFailed>) {
          out["status"] = "failed";
          put(out, "message", item.message);
          put(out, "time", item.time);
        } else {
          out["status"] = "expired";
          put(out, "time", item.time);
        }
      },
      value);
  return out;
}

integ::CommandAttempt Codec<integ::CommandAttempt>::decode(const Json &value) {
  ObjectDecoder fields(value);
  integ::CommandAttempt out;
  out.attemptID = fields.required<std::string>("attemptID");
  out.time = fields.required<integ::AttemptTime>("time");
  return out;
}

Json Codec<integ::CommandAttempt>::encode(const integ::CommandAttempt &value) {
  Json out = Json::object();
  put(out, "attemptID", value.attemptID);
  put(out, "time", value.time);
  return out;
}

integ::CommandAttemptStatus Codec<integ::CommandAttemptStatus>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string status = fields.required<std::string>("status");
  if (status == "pending") {
    integ::CommandAttemptPending out;
    out.message = fields.optional<std::string>("message");
    out.time = fields.required<integ::AttemptTime>("time");
    return out;
  }
  if (status == "complete") return integ::CommandAttemptComplete{fields.required<integ::AttemptTime>("time")};
  if (status == "failed") {
    const std::string message = fields.required<std::string>("message");
    return integ::CommandAttemptFailed{message, fields.required<integ::AttemptTime>("time")};
  }
  if (status == "expired") return integ::CommandAttemptExpired{fields.required<integ::AttemptTime>("time")};
  fields.fail("status", "unknown command attempt status");
}

Json Codec<integ::CommandAttemptStatus>::encode(const integ::CommandAttemptStatus &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, integ::CommandAttemptPending>) {
          out["status"] = "pending";
          put(out, "message", item.message);
          put(out, "time", item.time);
        } else if constexpr (std::is_same_v<T, integ::CommandAttemptComplete>) {
          out["status"] = "complete";
          put(out, "time", item.time);
        } else if constexpr (std::is_same_v<T, integ::CommandAttemptFailed>) {
          out["status"] = "failed";
          put(out, "message", item.message);
          put(out, "time", item.time);
        } else {
          out["status"] = "expired";
          put(out, "time", item.time);
        }
      },
      value);
  return out;
}

}  // namespace lazycode::schema
