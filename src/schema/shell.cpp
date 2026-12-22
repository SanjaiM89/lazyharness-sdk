#include "schema/shell.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::shell {

bool isValidID(std::string_view value) { return value.starts_with("sh_"); }

ID createID() { return "sh_" + identifier::ascending(); }

ID ascending(std::optional<ID> id) { return id ? *id : createID(); }

std::string_view toString(Status value) {
  switch (value) {
    case Status::running: return "running";
    case Status::exited: return "exited";
    case Status::timeout: return "timeout";
    case Status::killed: return "killed";
  }
  return "running";
}

std::optional<Status> statusFromString(std::string_view value) {
  if (value == "running") return Status::running;
  if (value == "exited") return Status::exited;
  if (value == "timeout") return Status::timeout;
  if (value == "killed") return Status::killed;
  return std::nullopt;
}

namespace events {

using event::field;

const event::Definition &Created() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "shell.created",
      .schema = {field<Info>("info")},
  });
  return definition;
}

const event::Definition &Exited() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "shell.exited",
      .schema = {field<std::string>("id"), event::optionalField<double>("exit"), field<Status>("status")},
  });
  return definition;
}

const event::Definition &Deleted() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "shell.deleted",
      .schema = {field<std::string>("id")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Created(), Exited(), Deleted()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::shell

namespace lazycode::schema {
namespace sh = shell;

sh::Status Codec<sh::Status>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = sh::statusFromString(text);
  if (!parsed) detail::mismatch("a shell status", value);
  return *parsed;
}

Json Codec<sh::Status>::encode(sh::Status value) { return std::string(sh::toString(value)); }

sh::Info Codec<sh::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sh::Info out;
  out.id = fields.required<std::string>("id");
  if (!sh::isValidID(out.id)) fields.fail("id", "expected a sh shell id");
  out.status = fields.required<sh::Status>("status");
  out.command = fields.required<std::string>("command");
  out.cwd = fields.required<std::string>("cwd");
  out.shell = fields.required<std::string>("shell");
  out.file = fields.required<std::string>("file");
  out.pid = fields.optional<int64_t>("pid");
  if (out.pid && *out.pid < 0) fields.fail("pid", "expected a non-negative integer");
  out.exit = fields.optional<double>("exit");
  out.signal = fields.optional<std::string>("signal");
  out.metadata = fields.required<sh::Metadata>("metadata");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.started = timeFields.required<double>("started");
  out.time.completed = timeFields.optional<double>("completed");
  return out;
}

Json Codec<sh::Info>::encode(const sh::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["status"] = sh::toString(value.status);
  out["command"] = value.command;
  out["cwd"] = value.cwd;
  out["shell"] = value.shell;
  out["file"] = value.file;
  put(out, "pid", value.pid);
  put(out, "exit", value.exit);
  put(out, "signal", value.signal);
  out["metadata"] = value.metadata;
  Json time = Json::object();
  time["started"] = value.time.started;
  put(time, "completed", value.time.completed);
  out["time"] = std::move(time);
  return out;
}

sh::CreateInput Codec<sh::CreateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sh::CreateInput out;
  out.command = fields.required<std::string>("command");
  out.cwd = fields.optional<std::string>("cwd");
  out.timeout = fields.optional<int64_t>("timeout");
  if (out.timeout && *out.timeout < 0) fields.fail("timeout", "expected a non-negative integer");
  out.metadata = fields.optional<sh::Metadata>("metadata");
  return out;
}

Json Codec<sh::CreateInput>::encode(const sh::CreateInput &value) {
  Json out = Json::object();
  out["command"] = value.command;
  put(out, "cwd", value.cwd);
  put(out, "timeout", value.timeout);
  put(out, "metadata", value.metadata);
  return out;
}

sh::OutputInput Codec<sh::OutputInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sh::OutputInput out;
  out.cursor = fields.optional<int64_t>("cursor");
  if (out.cursor && *out.cursor < 0) fields.fail("cursor", "expected a non-negative integer");
  out.limit = fields.optional<int64_t>("limit");
  if (out.limit && *out.limit < 0) fields.fail("limit", "expected a non-negative integer");
  return out;
}

Json Codec<sh::OutputInput>::encode(const sh::OutputInput &value) {
  Json out = Json::object();
  put(out, "cursor", value.cursor);
  put(out, "limit", value.limit);
  return out;
}

sh::Output Codec<sh::Output>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sh::Output out;
  out.output = fields.required<std::string>("output");
  out.cursor = fields.required<int64_t>("cursor");
  if (out.cursor < 0) fields.fail("cursor", "expected a non-negative integer");
  out.size = fields.required<int64_t>("size");
  if (out.size < 0) fields.fail("size", "expected a non-negative integer");
  out.truncated = fields.required<bool>("truncated");
  return out;
}

Json Codec<sh::Output>::encode(const sh::Output &value) {
  Json out = Json::object();
  out["output"] = value.output;
  out["cursor"] = value.cursor;
  out["size"] = value.size;
  out["truncated"] = value.truncated;
  return out;
}

}  // namespace lazycode::schema
