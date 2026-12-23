#include "schema/persistent_pty.hpp"

namespace lazycode::schema::persistent_pty {

bool isValidReadLines(int64_t value) { return value > 0 && value <= 65535; }

namespace events {

using event::field;

const event::Definition &Added() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "persistent-pty.added",
      .schema = {field<std::string>("sessionID"), field<Info>("terminal")},
  });
  return definition;
}

const event::Definition &Removed() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "persistent-pty.removed",
      .schema = {field<std::string>("sessionID"), field<std::string>("ptyID")},
  });
  return definition;
}

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "persistent-pty.updated",
      .schema = {field<std::string>("sessionID"), field<Info>("terminal")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Added(), Removed(), Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::persistent_pty

namespace lazycode::schema {
namespace pp = persistent_pty;

namespace {

int64_t requiredPositive(ObjectDecoder &fields, const char *key) {
  const int64_t value = fields.required<int64_t>(key);
  if (value <= 0) fields.fail(key, "expected a positive integer");
  return value;
}

int64_t requiredNonNegative(ObjectDecoder &fields, const char *key) {
  const int64_t value = fields.required<int64_t>(key);
  if (value < 0) fields.fail(key, "expected a non-negative integer");
  return value;
}

Json nullableString(const std::optional<std::string> &value) {
  return value ? Json(*value) : Json(nullptr);
}

}  // namespace

pp::Size Codec<pp::Size>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pp::Size out;
  out.cols = requiredPositive(fields, "cols");
  out.rows = requiredPositive(fields, "rows");
  return out;
}

Json Codec<pp::Size>::encode(const pp::Size &value) { return Json{{"cols", value.cols}, {"rows", value.rows}}; }

pp::Info Codec<pp::Info>::decode(const Json &value) {
  pp::Info out;
  out.base = decodeValue<pty::Info>(value);
  ObjectDecoder fields(value);
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  out.userTitle = fields.nullable<std::string>("userTitle");
  out.foregroundProcess = fields.nullable<std::string>("foregroundProcess");
  out.size = fields.required<pp::Size>("size");
  if (!fields.has("output")) fields.fail("output", "missing required property");
  ObjectDecoder outputFields(fields.value().at("output"), "output");
  out.output.head = requiredNonNegative(outputFields, "head");
  out.output.tail = requiredNonNegative(outputFields, "tail");
  return out;
}

Json Codec<pp::Info>::encode(const pp::Info &value) {
  Json out = encodeValue(value.base);
  out["sessionID"] = value.sessionID;
  out["userTitle"] = nullableString(value.userTitle);
  out["foregroundProcess"] = nullableString(value.foregroundProcess);
  out["size"] = encodeValue(value.size);
  out["output"] = Json{{"head", value.output.head}, {"tail", value.output.tail}};
  return out;
}

pp::Handoff Codec<pp::Handoff>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pp::Handoff out;
  out.directory = fields.required<std::string>("directory");
  out.instanceID = fields.required<std::string>("instanceID");
  out.ticket = fields.required<std::string>("ticket");
  out.expiresAt = fields.required<double>("expiresAt");
  return out;
}

Json Codec<pp::Handoff>::encode(const pp::Handoff &value) {
  return Json{{"directory", value.directory},
              {"instanceID", value.instanceID},
              {"ticket", value.ticket},
              {"expiresAt", value.expiresAt}};
}

pp::CreateInput Codec<pp::CreateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pp::CreateInput out;
  out.command = fields.optional<std::string>("command");
  out.args = fields.required<std::vector<std::string>>("args");
  out.cwd = fields.optional<std::string>("cwd");
  out.title = fields.required<std::string>("title");
  out.env = fields.required<std::map<std::string, std::string>>("env");
  out.size = fields.optional<pp::Size>("size");
  return out;
}

Json Codec<pp::CreateInput>::encode(const pp::CreateInput &value) {
  Json out = Json::object();
  put(out, "command", value.command);
  out["args"] = encodeValue(value.args);
  put(out, "cwd", value.cwd);
  out["title"] = value.title;
  out["env"] = encodeValue(value.env);
  put(out, "size", value.size);
  return out;
}

pp::UpdateInput Codec<pp::UpdateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pp::UpdateInput out;
  out.attachmentID = fields.optional<std::string>("attachmentID");
  out.size = fields.optional<pp::Size>("size");
  if (fields.has("title")) {
    const Json &raw = fields.value().at("title");
    if (raw.is_null()) {
      out.title.emplace();
    } else {
      out.title = fields.required<std::string>("title");
    }
  }
  return out;
}

Json Codec<pp::UpdateInput>::encode(const pp::UpdateInput &value) {
  Json out = Json::object();
  put(out, "attachmentID", value.attachmentID);
  put(out, "size", value.size);
  if (value.title) out["title"] = value.title->has_value() ? Json(**value.title) : Json(nullptr);
  return out;
}

pp::Cursor Codec<pp::Cursor>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pp::Cursor out;
  out.x = requiredNonNegative(fields, "x");
  out.y = requiredNonNegative(fields, "y");
  return out;
}

Json Codec<pp::Cursor>::encode(const pp::Cursor &value) { return Json{{"x", value.x}, {"y", value.y}}; }

pp::Bytes Codec<pp::Bytes>::decode(const Json &value) {
  if (!value.is_array()) detail::mismatch("array", value);
  pp::Bytes out;
  for (const Json &item : value) {
    if (!detail::integral(item)) detail::mismatch("byte", item);
    const int64_t byte = item.get<int64_t>();
    if (byte < 0 || byte > 255) detail::mismatch("byte", item);
    out.push_back(static_cast<uint8_t>(byte));
  }
  return out;
}

Json Codec<pp::Bytes>::encode(const pp::Bytes &value) {
  Json out = Json::array();
  for (const uint8_t byte : value) out.push_back(byte);
  return out;
}

pp::Snapshot Codec<pp::Snapshot>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pp::Snapshot out;
  out.info = fields.required<pp::Info>("info");
  out.text = fields.required<std::string>("text");
  out.checkpoint = fields.required<pp::Bytes>("checkpoint");
  out.cursor = fields.required<pp::Cursor>("cursor");
  return out;
}

Json Codec<pp::Snapshot>::encode(const pp::Snapshot &value) {
  return Json{{"info", encodeValue(value.info)},
              {"text", value.text},
              {"checkpoint", encodeValue(value.checkpoint)},
              {"cursor", encodeValue(value.cursor)}};
}

pp::ReadResult Codec<pp::ReadResult>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pp::ReadResult out;
  out.ptyID = fields.required<std::string>("ptyID");
  out.title = fields.required<std::string>("title");
  out.cwd = fields.required<std::string>("cwd");
  out.foregroundProcess = fields.nullable<std::string>("foregroundProcess");
  if (!fields.has("screen")) fields.fail("screen", "missing required property");
  ObjectDecoder screenFields(fields.value().at("screen"), "screen");
  out.screen.text = screenFields.required<std::string>("text");
  out.screen.cols = requiredPositive(screenFields, "cols");
  out.screen.rows = requiredPositive(screenFields, "rows");
  out.screen.cursor = screenFields.required<pp::Cursor>("cursor");
  return out;
}

Json Codec<pp::ReadResult>::encode(const pp::ReadResult &value) {
  Json screen = Json::object();
  screen["text"] = value.screen.text;
  screen["cols"] = value.screen.cols;
  screen["rows"] = value.screen.rows;
  screen["cursor"] = encodeValue(value.screen.cursor);
  Json out = Json::object();
  out["ptyID"] = value.ptyID;
  out["title"] = value.title;
  out["cwd"] = value.cwd;
  out["foregroundProcess"] = nullableString(value.foregroundProcess);
  out["screen"] = std::move(screen);
  return out;
}

}  // namespace lazycode::schema
