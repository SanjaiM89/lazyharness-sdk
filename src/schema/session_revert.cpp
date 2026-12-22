#include "schema/session_revert.hpp"

namespace lazycode::schema {
namespace rev = session_revert;

rev::Revert Codec<rev::Revert>::decode(const Json &value) {
  ObjectDecoder fields(value);
  rev::Revert out;
  out.messageID = fields.required<std::string>("messageID");
  if (!session_message::isValidID(out.messageID)) fields.fail("messageID", "expected a msg_ message id");
  out.partID = fields.optional<std::string>("partID");
  out.snapshot = fields.optional<std::string>("snapshot");
  out.files = fields.optional<std::vector<file_diff::Info>>("files");
  return out;
}

Json Codec<rev::Revert>::encode(const rev::Revert &value) {
  Json out = Json::object();
  out["messageID"] = value.messageID;
  put(out, "partID", value.partID);
  put(out, "snapshot", value.snapshot);
  put(out, "files", value.files);
  return out;
}

rev::RevertV1 Codec<rev::RevertV1>::decode(const Json &value) {
  ObjectDecoder fields(value);
  rev::RevertV1 out;
  out.messageID = fields.required<std::string>("messageID");
  out.partID = fields.optional<std::string>("partID");
  out.snapshot = fields.optional<std::string>("snapshot");
  out.diff = fields.optional<std::string>("diff");
  if (fields.has("files")) {
    std::vector<rev::FileDiffV1> files;
    for (const Json &item : fields.value().at("files")) {
      ObjectDecoder fileFields(item);
      rev::FileDiffV1 file;
      file.path = fileFields.required<std::string>("path");
      file.status = fileFields.required<file_diff::Status>("status");
      file.additions = fileFields.required<double>("additions");
      file.deletions = fileFields.required<double>("deletions");
      file.patch = fileFields.required<std::string>("patch");
      files.push_back(std::move(file));
    }
    out.files = std::move(files);
  }
  return out;
}

Json Codec<rev::RevertV1>::encode(const rev::RevertV1 &value) {
  Json out = Json::object();
  out["messageID"] = value.messageID;
  put(out, "partID", value.partID);
  put(out, "snapshot", value.snapshot);
  put(out, "diff", value.diff);
  if (value.files) {
    Json files = Json::array();
    for (const auto &file : *value.files) {
      files.push_back(Json{{"path", file.path},
                           {"status", file_diff::toString(file.status)},
                           {"additions", file.additions},
                           {"deletions", file.deletions},
                           {"patch", file.patch}});
    }
    out["files"] = std::move(files);
  }
  return out;
}

}  // namespace lazycode::schema

namespace lazycode::schema::session_revert {

Revert decodePersistedRevert(const Json &value) {
  const auto current = decode<Revert>(value);
  if (current) return *current;
  const auto legacy = decode<RevertV1>(value);
  if (!legacy) throw DecodeFailure{DecodeError{{Issue{"", "expected a persisted revert"}}}};
  Revert out;
  out.messageID = legacy->messageID;
  out.partID = legacy->partID;
  out.snapshot = legacy->snapshot;
  if (legacy->files) {
    std::vector<file_diff::Info> files;
    for (const auto &file : *legacy->files) {
      files.push_back(file_diff::Info{
          .file = file.path,
          .patch = file.patch,
          .additions = static_cast<int64_t>(file.additions),
          .deletions = static_cast<int64_t>(file.deletions),
          .status = file.status,
      });
    }
    out.files = std::move(files);
  }
  return out;
}

Json encodePersistedRevert(const Revert &value) { return encode(value); }

}  // namespace lazycode::schema::session_revert
