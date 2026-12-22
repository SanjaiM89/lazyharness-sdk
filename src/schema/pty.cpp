#include "schema/pty.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::pty {

bool isValidID(std::string_view value) { return value.starts_with("pty"); }

ID createID() { return "pty_" + identifier::ascending(); }

ID ascending(std::optional<ID> id) { return id ? *id : createID(); }

std::string_view toString(Status value) { return value == Status::running ? "running" : "exited"; }

std::optional<Status> statusFromString(std::string_view value) {
  if (value == "running") return Status::running;
  if (value == "exited") return Status::exited;
  return std::nullopt;
}

namespace events {

using event::field;

const event::Definition &Created() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "pty.created",
      .schema = {field<Info>("info")},
  });
  return definition;
}

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "pty.updated",
      .schema = {field<Info>("info")},
  });
  return definition;
}

const event::Definition &Exited() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "pty.exited",
      .schema = {field<std::string>("id"), field<int64_t>("exitCode")},
  });
  return definition;
}

const event::Definition &Deleted() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "pty.deleted",
      .schema = {field<std::string>("id")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Created(), Updated(), Exited(), Deleted()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::pty

namespace lazycode::schema {
namespace pty_ns = pty;

pty_ns::Status Codec<pty_ns::Status>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = pty_ns::statusFromString(text);
  if (!parsed) detail::mismatch("a pty status", value);
  return *parsed;
}

Json Codec<pty_ns::Status>::encode(pty_ns::Status value) { return std::string(pty_ns::toString(value)); }

pty_ns::Info Codec<pty_ns::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pty_ns::Info out;
  out.id = fields.required<std::string>("id");
  if (!pty_ns::isValidID(out.id)) fields.fail("id", "expected a pty id");
  out.title = fields.required<std::string>("title");
  out.command = fields.required<std::string>("command");
  out.args = fields.required<std::vector<std::string>>("args");
  out.cwd = fields.required<std::string>("cwd");
  out.status = fields.required<pty_ns::Status>("status");
  out.pid = fields.required<int64_t>("pid");
  if (out.pid < 0) fields.fail("pid", "expected a non-negative integer");
  out.exitCode = fields.optional<int64_t>("exitCode");
  if (out.exitCode && *out.exitCode < 0) fields.fail("exitCode", "expected a non-negative integer");
  return out;
}

Json Codec<pty_ns::Info>::encode(const pty_ns::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["title"] = value.title;
  out["command"] = value.command;
  out["args"] = value.args;
  out["cwd"] = value.cwd;
  out["status"] = pty_ns::toString(value.status);
  out["pid"] = value.pid;
  put(out, "exitCode", value.exitCode);
  return out;
}

pty_ns::CreateInput Codec<pty_ns::CreateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pty_ns::CreateInput out;
  out.command = fields.optional<std::string>("command");
  out.args = fields.optional<std::vector<std::string>>("args");
  out.cwd = fields.optional<std::string>("cwd");
  out.title = fields.optional<std::string>("title");
  out.env = fields.optional<std::map<std::string, std::string>>("env");
  return out;
}

Json Codec<pty_ns::CreateInput>::encode(const pty_ns::CreateInput &value) {
  Json out = Json::object();
  put(out, "command", value.command);
  put(out, "args", value.args);
  put(out, "cwd", value.cwd);
  put(out, "title", value.title);
  put(out, "env", value.env);
  return out;
}

pty_ns::UpdateInput Codec<pty_ns::UpdateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pty_ns::UpdateInput out;
  out.title = fields.optional<std::string>("title");
  if (fields.has("size")) {
    ObjectDecoder sizeFields(fields.value().at("size"));
    pty_ns::Size size;
    size.rows = sizeFields.required<int64_t>("rows");
    if (size.rows <= 0) sizeFields.fail("rows", "expected a positive integer");
    size.cols = sizeFields.required<int64_t>("cols");
    if (size.cols <= 0) sizeFields.fail("cols", "expected a positive integer");
    out.size = size;
  }
  return out;
}

Json Codec<pty_ns::UpdateInput>::encode(const pty_ns::UpdateInput &value) {
  Json out = Json::object();
  put(out, "title", value.title);
  if (value.size) out["size"] = Json{{"rows", value.size->rows}, {"cols", value.size->cols}};
  return out;
}

}  // namespace lazycode::schema
