#include "schema/environment.hpp"

namespace lazycode::schema::environment {

std::string_view toString(FileType value) {
  switch (value) {
    case FileType::file: return "file";
    case FileType::directory: return "directory";
    case FileType::symlink: return "symlink";
    case FileType::other: return "other";
  }
  return "other";
}

}  // namespace lazycode::schema::environment

namespace lazycode::schema {
namespace env = environment;

env::Place Codec<env::Place>::decode(const Json &value) {
  ObjectDecoder fields(value);
  env::Place out;
  out.absolute = fields.required<std::string>("absolute");
  if (!fields.has("environment")) fields.fail("environment", "missing required property");
  const Json environment = fields.value().at("environment");
  ObjectDecoder environmentFields(environment);
  out.environment.id = environmentFields.required<std::string>("id");
  return out;
}

Json Codec<env::Place>::encode(const env::Place &value) {
  Json out = Json::object();
  out["absolute"] = value.absolute;
  out["environment"] = Json{{"id", value.environment.id}};
  return out;
}

env::FileType Codec<env::FileType>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "file") return env::FileType::file;
  if (text == "directory") return env::FileType::directory;
  if (text == "symlink") return env::FileType::symlink;
  if (text == "other") return env::FileType::other;
  detail::mismatch("a file type", value);
}

Json Codec<env::FileType>::encode(env::FileType value) { return std::string(env::toString(value)); }

env::FileError Codec<env::FileError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string tag = fields.required<std::string>("_tag");
  if (tag == "Environment.NotFound") {
    env::NotFound out;
    out.path = fields.required<std::string>("path");
    return out;
  }
  if (tag == "Environment.WrongKind") {
    env::WrongKind out;
    out.path = fields.required<std::string>("path");
    out.actual = fields.required<env::FileType>("actual");
    return out;
  }
  if (tag == "Environment.Failed") {
    env::Failed out;
    out.path = fields.required<std::string>("path");
    out.cause = value.contains("cause") ? value.at("cause") : Json();
    if (!value.contains("cause")) fields.fail("cause", "missing required property");
    out.transient = fields.optional<bool>("transient");
    return out;
  }
  fields.fail("_tag", "unknown environment error");
}

Json Codec<env::FileError>::encode(const env::FileError &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &error) {
        using T = std::decay_t<decltype(error)>;
        if constexpr (std::is_same_v<T, env::NotFound>) {
          out["_tag"] = "Environment.NotFound";
          out["path"] = error.path;
        } else if constexpr (std::is_same_v<T, env::WrongKind>) {
          out["_tag"] = "Environment.WrongKind";
          out["path"] = error.path;
          out["actual"] = env::toString(error.actual);
        } else {
          out["_tag"] = "Environment.Failed";
          out["path"] = error.path;
          out["cause"] = error.cause;
          put(out, "transient", error.transient);
        }
      },
      value);
  return out;
}

}  // namespace lazycode::schema
