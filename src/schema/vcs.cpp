#include "schema/vcs.hpp"

namespace lazycode::schema::vcs {

std::string_view toString(BaseSource value) { return value == BaseSource::reflog ? "reflog" : "default"; }

std::string_view toString(Mode value) {
  switch (value) {
    case Mode::working: return "working";
    case Mode::branch: return "branch";
    case Mode::committed: return "committed";
  }
  return "working";
}

std::optional<Mode> modeFromString(std::string_view value) {
  if (value == "working") return Mode::working;
  if (value == "branch") return Mode::branch;
  if (value == "committed") return Mode::committed;
  return std::nullopt;
}

std::string_view toString(Untracked value) { return value == Untracked::files ? "files" : "folders"; }

std::optional<Untracked> untrackedFromString(std::string_view value) {
  if (value == "files") return Untracked::files;
  if (value == "folders") return Untracked::folders;
  return std::nullopt;
}

}  // namespace lazycode::schema::vcs

namespace lazycode::schema {
namespace vcs_ns = vcs;

vcs_ns::Branch Codec<vcs_ns::Branch>::decode(const Json &value) {
  ObjectDecoder fields(value);
  vcs_ns::Branch out;
  out.current = fields.optional<std::string>("current");
  out.default_ = fields.optional<std::string>("default");
  return out;
}

Json Codec<vcs_ns::Branch>::encode(const vcs_ns::Branch &value) {
  Json out = Json::object();
  put(out, "current", value.current);
  put(out, "default", value.default_);
  return out;
}

vcs_ns::Info Codec<vcs_ns::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  vcs_ns::Info out;
  out.provider = fields.optional<std::string>("provider");
  out.branch = fields.required<vcs_ns::Branch>("branch");
  return out;
}

Json Codec<vcs_ns::Info>::encode(const vcs_ns::Info &value) {
  Json out = Json::object();
  put(out, "provider", value.provider);
  out["branch"] = encodeValue(value.branch);
  return out;
}

vcs_ns::Base Codec<vcs_ns::Base>::decode(const Json &value) {
  ObjectDecoder fields(value);
  vcs_ns::Base out;
  out.name = fields.required<std::string>("name");
  out.ref = fields.required<std::string>("ref");
  const std::string source = fields.required<std::string>("source");
  if (source == "reflog") {
    out.source = vcs_ns::BaseSource::reflog;
  } else if (source == "default") {
    out.source = vcs_ns::BaseSource::default_;
  } else {
    fields.fail("source", "unknown base source");
  }
  return out;
}

Json Codec<vcs_ns::Base>::encode(const vcs_ns::Base &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["ref"] = value.ref;
  out["source"] = vcs_ns::toString(value.source);
  return out;
}

vcs_ns::Mode Codec<vcs_ns::Mode>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = vcs_ns::modeFromString(text);
  if (!parsed) detail::mismatch("a vcs mode", value);
  return *parsed;
}

Json Codec<vcs_ns::Mode>::encode(vcs_ns::Mode value) { return std::string(vcs_ns::toString(value)); }

vcs_ns::Untracked Codec<vcs_ns::Untracked>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = vcs_ns::untrackedFromString(text);
  if (!parsed) detail::mismatch("an untracked listing mode", value);
  return *parsed;
}

Json Codec<vcs_ns::Untracked>::encode(vcs_ns::Untracked value) { return std::string(vcs_ns::toString(value)); }

vcs_ns::FileStatus Codec<vcs_ns::FileStatus>::decode(const Json &value) {
  ObjectDecoder fields(value);
  vcs_ns::FileStatus out;
  out.file = fields.required<std::string>("file");
  out.additions = fields.required<int64_t>("additions");
  if (out.additions < 0) fields.fail("additions", "expected a non-negative integer");
  out.deletions = fields.required<int64_t>("deletions");
  if (out.deletions < 0) fields.fail("deletions", "expected a non-negative integer");
  out.status = fields.required<file_diff::Status>("status");
  return out;
}

Json Codec<vcs_ns::FileStatus>::encode(const vcs_ns::FileStatus &value) {
  Json out = Json::object();
  out["file"] = value.file;
  out["additions"] = value.additions;
  out["deletions"] = value.deletions;
  out["status"] = file_diff::toString(value.status);
  return out;
}

}  // namespace lazycode::schema
