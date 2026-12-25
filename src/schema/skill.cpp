#include "schema/skill.hpp"

#include "schema/permission_policy.hpp"

namespace lazycode::schema::skill {

std::vector<Info> available(const std::vector<Info> &skills, const permission_policy::Policy &policy) {
  std::vector<Info> result;
  for (const Info &skill : skills) {
    if (permission_policy::evaluate(policy, "skill", skill.id).effect != permission::Effect::deny) {
      result.push_back(skill);
    }
  }
  return result;
}

bool equals(const Source &a, const Source &b) {
  if (a.index() != b.index()) return false;
  if (const auto *left = std::get_if<DirectorySource>(&a)) return left->path == std::get<DirectorySource>(b).path;
  if (const auto *left = std::get_if<UrlSource>(&a)) return left->url == std::get<UrlSource>(b).url;
  return std::get<EmbeddedSource>(a).skill.id == std::get<EmbeddedSource>(b).skill.id;
}

std::string key(const Source &source) {
  if (const auto *directory = std::get_if<DirectorySource>(&source)) return "directory:" + directory->path;
  if (const auto *url = std::get_if<UrlSource>(&source)) return "url:" + url->url;
  return "embedded:" + std::get<EmbeddedSource>(source).skill.id;
}

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "skill.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::skill

namespace lazycode::schema {
namespace sk = skill;

sk::Info Codec<sk::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sk::Info out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.description = fields.optional<std::string>("description");
  out.autoinvoke = fields.optional<bool>("autoinvoke");
  out.path = fields.required<std::string>("path");
  out.content = fields.required<std::string>("content");
  return out;
}

Json Codec<sk::Info>::encode(const sk::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["name"] = value.name;
  put(out, "description", value.description);
  put(out, "autoinvoke", value.autoinvoke);
  out["path"] = value.path;
  out["content"] = value.content;
  return out;
}

sk::Source Codec<sk::Source>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "directory") {
    sk::DirectorySource out;
    out.path = fields.required<std::string>("path");
    return out;
  }
  if (type == "url") {
    sk::UrlSource out;
    out.url = fields.required<std::string>("url");
    return out;
  }
  if (type == "embedded") {
    sk::EmbeddedSource out;
    out.skill = fields.required<sk::Info>("skill");
    return out;
  }
  fields.fail("type", "unknown skill source");
}

Json Codec<sk::Source>::encode(const sk::Source &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &source) {
        using T = std::decay_t<decltype(source)>;
        if constexpr (std::is_same_v<T, sk::DirectorySource>) {
          out["type"] = "directory";
          out["path"] = source.path;
        } else if constexpr (std::is_same_v<T, sk::UrlSource>) {
          out["type"] = "url";
          out["url"] = source.url;
        } else {
          out["type"] = "embedded";
          out["skill"] = encodeValue(source.skill);
        }
      },
      value);
  return out;
}

}  // namespace lazycode::schema
