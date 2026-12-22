#include "schema/file_diff.hpp"

namespace lazycode::schema::file_diff {

std::string_view toString(Status value) {
  switch (value) {
    case Status::added: return "added";
    case Status::deleted: return "deleted";
    case Status::modified: return "modified";
  }
  return "modified";
}

std::optional<Status> statusFromString(std::string_view value) {
  if (value == "added") return Status::added;
  if (value == "deleted") return Status::deleted;
  if (value == "modified") return Status::modified;
  return std::nullopt;
}

}  // namespace lazycode::schema::file_diff

namespace lazycode::schema {
namespace diff = file_diff;

diff::Info Codec<diff::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  diff::Info out;
  out.file = fields.required<std::string>("file");
  out.patch = fields.required<std::string>("patch");
  out.additions = fields.required<int64_t>("additions");
  if (out.additions < 0) fields.fail("additions", "expected a non-negative integer");
  out.deletions = fields.required<int64_t>("deletions");
  if (out.deletions < 0) fields.fail("deletions", "expected a non-negative integer");
  out.status = fields.required<diff::Status>("status");
  if (fields.has("more")) {
    if (!fields.required<bool>("more")) fields.fail("more", "expected true");
    out.more = true;
  }
  return out;
}

Json Codec<diff::Info>::encode(const diff::Info &value) {
  Json out = Json::object();
  out["file"] = value.file;
  out["patch"] = value.patch;
  out["additions"] = value.additions;
  out["deletions"] = value.deletions;
  out["status"] = diff::toString(value.status);
  if (value.more) out["more"] = true;
  return out;
}

diff::LegacyInfo Codec<diff::LegacyInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  diff::LegacyInfo out;
  out.file = fields.optional<std::string>("file");
  out.patch = fields.optional<std::string>("patch");
  out.additions = fields.required<double>("additions");
  out.deletions = fields.required<double>("deletions");
  out.status = fields.optional<diff::Status>("status");
  return out;
}

Json Codec<diff::LegacyInfo>::encode(const diff::LegacyInfo &value) {
  Json out = Json::object();
  put(out, "file", value.file);
  put(out, "patch", value.patch);
  out["additions"] = value.additions;
  out["deletions"] = value.deletions;
  if (value.status) out["status"] = diff::toString(*value.status);
  return out;
}

diff::Status Codec<diff::Status>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = diff::statusFromString(text);
  if (!parsed) detail::mismatch("a file diff status", value);
  return *parsed;
}

Json Codec<diff::Status>::encode(diff::Status value) { return std::string(diff::toString(value)); }

}  // namespace lazycode::schema
