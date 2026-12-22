#include "schema/reference.hpp"

namespace lazycode::schema::reference {

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "reference.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::reference

namespace lazycode::schema {
namespace ref = reference;

ref::Source Codec<ref::Source>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "local") {
    ref::LocalSource out;
    out.path = fields.required<std::string>("path");
    out.description = fields.optional<std::string>("description");
    out.hidden = fields.optional<bool>("hidden");
    return out;
  }
  if (type == "git") {
    ref::GitSource out;
    out.repository = fields.required<std::string>("repository");
    out.branch = fields.optional<std::string>("branch");
    out.description = fields.optional<std::string>("description");
    out.hidden = fields.optional<bool>("hidden");
    return out;
  }
  fields.fail("type", "unknown reference source");
}

Json Codec<ref::Source>::encode(const ref::Source &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &source) {
        using T = std::decay_t<decltype(source)>;
        if constexpr (std::is_same_v<T, ref::LocalSource>) {
          out["type"] = "local";
          out["path"] = source.path;
        } else {
          out["type"] = "git";
          out["repository"] = source.repository;
          put(out, "branch", source.branch);
        }
        put(out, "description", source.description);
        put(out, "hidden", source.hidden);
      },
      value);
  return out;
}

ref::Info Codec<ref::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ref::Info out;
  out.name = fields.required<std::string>("name");
  out.path = fields.required<std::string>("path");
  out.description = fields.optional<std::string>("description");
  out.hidden = fields.optional<bool>("hidden");
  out.source = fields.required<ref::Source>("source");
  return out;
}

Json Codec<ref::Info>::encode(const ref::Info &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["path"] = value.path;
  put(out, "description", value.description);
  put(out, "hidden", value.hidden);
  out["source"] = encodeValue(value.source);
  return out;
}

}  // namespace lazycode::schema
