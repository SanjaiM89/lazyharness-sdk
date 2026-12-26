#include "schema/session_cwd_instructions.hpp"

#include <utility>

#include "util/path.hpp"

namespace lazycode::schema::session_cwd_instructions {

namespace inst = ::lazycode::util::instructions;

std::vector<std::string> filenames(bool claude) {
  if (claude) return {"AGENTS.md", "CLAUDE.md"};
  return {"AGENTS.md"};
}

std::string render(const std::vector<File> &files) {
  std::string out;
  for (size_t index = 0; index < files.size(); ++index) {
    if (index != 0) out += "\n\n";
    out += "Instructions from: " + files[index].path + "\n" + files[index].content;
  }
  return out;
}

std::string render(const Value &value) {
  if (std::holds_alternative<File>(value)) return render(std::vector<File>{std::get<File>(value)});
  return render(std::get<std::vector<File>>(value));
}

std::optional<session_cwd::Resolved> effectiveCwd(const std::optional<session_cwd::Resolved> &cwd, bool local,
                                                 const std::string &directory,
                                                 const std::string &environmentID) {
  if (cwd) return cwd;
  if (local) return std::nullopt;
  return session_cwd::Resolved{directory, environment::Place::Environment{environmentID}};
}

bool coveredByDiscovery(const Context &context, const session_cwd::Resolved &cwd) {
  if (!context.local || cwd.environment.id != context.environmentID) return false;
  if (cwd.absolute == context.directory) return true;
  return ::lazycode::util::containsDirectory(context.projectDirectory, cwd.absolute) &&
         ::lazycode::util::containsDirectory(cwd.absolute, context.directory);
}

bool shouldSkip(const std::optional<session_cwd::Resolved> &effective, bool discoveryProject,
                const Context &context, bool environmentAvailable) {
  if (!effective || !discoveryProject || !environmentAvailable) return true;
  return coveredByDiscovery(context, *effective);
}

std::string stopDirectory(const Context &context, const session_cwd::Resolved &cwd) {
  if (!context.local && cwd.environment.id == context.environmentID &&
      ::lazycode::util::containsDirectory(context.projectDirectory, cwd.absolute)) {
    return context.projectDirectory;
  }
  return cwd.absolute;
}

inst::ReadValue<Value> readResult(bool unavailable, bool hasStored, const std::vector<File> &files) {
  if (unavailable && hasStored) return inst::unavailable;
  if (files.empty()) return inst::removed;
  if (files.size() == 1) return Value{files.front()};
  return Value{files};
}

inst::ReadValue<Value> nonReadyResult(bool hasStored) {
  if (hasStored) return inst::unavailable;
  return inst::removed;
}

inst::List makeSource(std::function<inst::ReadValue<Value>()> read) {
  inst::Definition<Value> definition{
      .key = std::string(KEY),
      .read = std::move(read),
      .initial = [](const Value &value) { return render(value); },
      .changed =
          [](const Value &, const Value &current) -> std::optional<std::string> { return render(current); },
      .removed =
          [](const Value &) -> std::optional<std::string> { return std::string(REMOVED_TEXT); },
  };
  return inst::make(std::move(definition));
}

}  // namespace lazycode::schema::session_cwd_instructions

namespace lazycode::schema {

namespace sci = session_cwd_instructions;

sci::File Codec<sci::File>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sci::File out;
  out.path = fields.required<std::string>("path");
  out.content = fields.required<std::string>("content");
  return out;
}

Json Codec<sci::File>::encode(const sci::File &value) {
  Json out = Json::object();
  out["path"] = value.path;
  out["content"] = value.content;
  return out;
}

}  // namespace lazycode::schema
