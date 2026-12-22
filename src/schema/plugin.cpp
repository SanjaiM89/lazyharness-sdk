#include "schema/plugin.hpp"

namespace lazycode::schema::plugin {

std::string_view toString(StateStatus value) { return value == StateStatus::active ? "active" : "failed"; }

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "plugin.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::plugin

namespace lazycode::schema {
namespace pl = plugin;

namespace {

bool readTrueFlag(ObjectDecoder &fields, std::string_view key) {
  if (!fields.has(key)) return false;
  if (!fields.required<bool>(key)) fields.fail(key, "expected true");
  return true;
}

}  // namespace

pl::Source Codec<pl::Source>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "builtin") return pl::Builtin{};
  if (type == "package") {
    pl::Package out;
    out.target = fields.required<std::string>("target");
    out.version = fields.optional<std::string>("version");
    out.outdated = readTrueFlag(fields, "outdated");
    out.updating = readTrueFlag(fields, "updating");
    return out;
  }
  if (type == "local") {
    pl::Local out;
    out.path = fields.required<std::string>("path");
    return out;
  }
  if (type == "sdk") return pl::Sdk{};
  fields.fail("type", "unknown plugin source");
}

Json Codec<pl::Source>::encode(const pl::Source &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &source) {
        using T = std::decay_t<decltype(source)>;
        if constexpr (std::is_same_v<T, pl::Builtin>) {
          out["type"] = "builtin";
        } else if constexpr (std::is_same_v<T, pl::Package>) {
          out["type"] = "package";
          out["target"] = source.target;
          put(out, "version", source.version);
          if (source.outdated) out["outdated"] = true;
          if (source.updating) out["updating"] = true;
        } else if constexpr (std::is_same_v<T, pl::Local>) {
          out["type"] = "local";
          out["path"] = source.path;
        } else {
          out["type"] = "sdk";
        }
      },
      value);
  return out;
}

pl::Features Codec<pl::Features>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pl::Features out;
  out.server = readTrueFlag(fields, "server");
  out.tui = readTrueFlag(fields, "tui");
  out.rpc = readTrueFlag(fields, "rpc");
  out.gui = readTrueFlag(fields, "gui");
  return out;
}

Json Codec<pl::Features>::encode(const pl::Features &value) {
  Json out = Json::object();
  if (value.server) out["server"] = true;
  if (value.tui) out["tui"] = true;
  if (value.rpc) out["rpc"] = true;
  if (value.gui) out["gui"] = true;
  return out;
}

pl::GuiFile Codec<pl::GuiFile>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pl::GuiFile out;
  out.path = fields.required<std::string>("path");
  out.content = fields.required<std::string>("content");
  return out;
}

Json Codec<pl::GuiFile>::encode(const pl::GuiFile &value) {
  return Json{{"path", value.path}, {"content", value.content}};
}

pl::GuiBundle Codec<pl::GuiBundle>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pl::GuiBundle out;
  out.directory = fields.required<std::string>("directory");
  out.manifest = fields.required<std::string>("manifest");
  out.revision = fields.required<std::string>("revision");
  out.options = fields.required<std::map<std::string, Json>>("options");
  out.files = fields.optional<std::vector<pl::GuiFile>>("files");
  out.filesError = fields.optional<std::string>("filesError");
  return out;
}

Json Codec<pl::GuiBundle>::encode(const pl::GuiBundle &value) {
  Json out = Json::object();
  out["directory"] = value.directory;
  out["manifest"] = value.manifest;
  out["revision"] = value.revision;
  out["options"] = value.options;
  put(out, "files", value.files);
  put(out, "filesError", value.filesError);
  return out;
}

pl::State Codec<pl::State>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pl::State out;
  const std::string status = fields.required<std::string>("status");
  if (status == "active") {
    out.status = pl::StateStatus::active;
  } else if (status == "failed") {
    out.status = pl::StateStatus::failed;
    out.error = fields.required<std::string>("error");
    out.ref = fields.optional<std::string>("ref");
  } else {
    fields.fail("status", "unknown plugin state");
  }
  return out;
}

Json Codec<pl::State>::encode(const pl::State &value) {
  Json out = Json::object();
  out["status"] = pl::toString(value.status);
  if (value.status == pl::StateStatus::failed) {
    out["error"] = value.error;
    put(out, "ref", value.ref);
  }
  return out;
}

pl::Info Codec<pl::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pl::Info out;
  out.id = fields.optional<std::string>("id");
  out.source = fields.required<pl::Source>("source");
  out.features = fields.required<pl::Features>("features");
  out.state = fields.required<pl::State>("state");
  return out;
}

Json Codec<pl::Info>::encode(const pl::Info &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["source"] = encodeValue(value.source);
  out["features"] = encodeValue(value.features);
  out["state"] = encodeValue(value.state);
  return out;
}

}  // namespace lazycode::schema
