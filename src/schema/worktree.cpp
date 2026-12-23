#include "schema/worktree.hpp"

#include <algorithm>
#include <cctype>

namespace lazycode::schema::worktree {
namespace {

std::string trimAscii(std::string_view text) {
  size_t start = 0;
  size_t end = text.size();
  const auto space = [](char letter) { return std::isspace(static_cast<unsigned char>(letter)) != 0; };
  while (start < end && space(text[start])) start++;
  while (end > start && space(text[end - 1])) end--;
  return std::string(text.substr(start, end - start));
}

// JS path normalization used by adopt: forward slashes, no empty or "."
// segments, ".." pops the previous segment.
std::string normalize(const std::string &value) {
  std::string text = value;
  std::replace(text.begin(), text.end(), '\\', '/');
  std::string result;
  size_t index = 0;
  while (index <= text.size()) {
    const size_t slash = text.find('/', index);
    const std::string segment =
        text.substr(index, slash == std::string::npos ? std::string::npos : slash - index);
    if (segment.empty() || segment == ".") {
      // Keep nothing.
    } else if (segment == "..") {
      const size_t last = result.rfind('/');
      result = last == std::string::npos ? std::string() : result.substr(0, last);
    } else {
      result += "/" + segment;
    }
    if (slash == std::string::npos) break;
    index = slash + 1;
  }
  return result;
}

std::string lower(std::string value) {
  for (char &letter : value) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  return value;
}

bool windowsRoot(const std::string &root) {
  return root.size() >= 3 && root[0] == '/' && std::isalpha(static_cast<unsigned char>(root[1])) != 0 && root[2] == ':';
}

}  // namespace

std::optional<StrategyID> decodeStrategyID(std::string_view value) {
  std::string trimmed = trimAscii(value);
  if (trimmed.empty()) return std::nullopt;
  return trimmed;
}

std::optional<Adopted> adopt(const SessionPlace &session, const ResolvedData &event) {
  if (session.workspaceID) return std::nullopt;
  const bool adoptedProject =
      event.adopted &&
      std::find(event.adopted->begin(), event.adopted->end(), session.projectID) != event.adopted->end();
  if (session.projectID != event.previous && session.projectID != project_id::Global && !adoptedProject)
    return std::nullopt;
  if (session.projectID == event.projectID) return std::nullopt;
  const std::string directory = normalize(session.directory);
  const std::string root = normalize(event.directory);
  const bool windows = windowsRoot(root);
  const std::string key = windows ? lower(directory) : directory;
  const std::string parent = windows ? lower(root) : root;
  if (key != parent && !key.starts_with(parent + "/")) return std::nullopt;
  return Adopted{.projectID = event.projectID,
                 .subpath = key == parent ? std::nullopt : std::optional<std::string>(directory.substr(root.size() + 1))};
}

namespace events {

using event::field;

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "worktree.updated",
      .schema = {field<std::string>("projectID")},
  });
  return definition;
}

const event::Definition &Resolved() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "worktree.resolved",
      .durable = event::DurableInfo{.version = 1, .aggregate = "projectID"},
      .schema = {field<std::string>("projectID"), field<std::string>("directory"), field<std::string>("previous"),
                 event::optionalField<std::vector<std::string>>("adopted")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated(), Resolved()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::worktree

namespace lazycode::schema {
namespace wt = worktree;

wt::OperationError Codec<wt::OperationError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wt::OperationError out;
  out.message = fields.required<std::string>("message");
  out.forceRequired = fields.optional<bool>("forceRequired");
  return out;
}

Json Codec<wt::OperationError>::encode(const wt::OperationError &value) {
  Json out = Json::object();
  out["message"] = value.message;
  put(out, "forceRequired", value.forceRequired);
  return out;
}

wt::CreateInput Codec<wt::CreateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wt::CreateInput out;
  out.projectID = fields.required<std::string>("projectID");
  out.from = fields.optional<std::string>("from");
  const auto branch = fields.optional<std::string>("branch");
  if (branch) {
    const auto trimmed = wt::decodeStrategyID(*branch);
    if (!trimmed) fields.fail("branch", "expected a non-empty branch");
    out.branch = *trimmed;
  }
  out.directory = fields.optional<std::string>("directory");
  out.name = fields.optional<std::string>("name");
  return out;
}

Json Codec<wt::CreateInput>::encode(const wt::CreateInput &value) {
  Json out = Json::object();
  out["projectID"] = value.projectID;
  put(out, "from", value.from);
  put(out, "branch", value.branch);
  put(out, "directory", value.directory);
  put(out, "name", value.name);
  return out;
}

wt::RemoveInput Codec<wt::RemoveInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wt::RemoveInput out;
  out.projectID = fields.required<std::string>("projectID");
  out.directory = fields.required<std::string>("directory");
  out.force = fields.required<bool>("force");
  return out;
}

Json Codec<wt::RemoveInput>::encode(const wt::RemoveInput &value) {
  Json out = Json::object();
  out["projectID"] = value.projectID;
  out["directory"] = value.directory;
  out["force"] = value.force;
  return out;
}

wt::Info Codec<wt::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wt::Info out;
  out.directory = fields.required<std::string>("directory");
  return out;
}

Json Codec<wt::Info>::encode(const wt::Info &value) { return Json{{"directory", value.directory}}; }

wt::Directory Codec<wt::Directory>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wt::Directory out;
  out.directory = fields.required<std::string>("directory");
  out.strategy = fields.optional<std::string>("strategy");
  return out;
}

Json Codec<wt::Directory>::encode(const wt::Directory &value) {
  Json out = Json::object();
  out["directory"] = value.directory;
  put(out, "strategy", value.strategy);
  return out;
}

wt::ListEntry Codec<wt::ListEntry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wt::ListEntry out;
  out.directory = fields.required<std::string>("directory");
  const std::string type = fields.required<std::string>("type");
  if (type == "root") {
    out.type = wt::ListEntry::Type::root;
  } else if (type == "worktree") {
    out.type = wt::ListEntry::Type::worktree;
  } else {
    fields.fail("type", "unknown list entry type");
  }
  return out;
}

Json Codec<wt::ListEntry>::encode(const wt::ListEntry &value) {
  Json out = Json::object();
  out["directory"] = value.directory;
  out["type"] = value.type == wt::ListEntry::Type::root ? "root" : "worktree";
  return out;
}

}  // namespace lazycode::schema
