#include "schema/codemode_diffs.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "schema/tool_file_diff.hpp"

namespace lazycode::schema::codemode_diffs {
namespace {

constexpr const char *CREATED_PREFIX = "Created file successfully: ";
constexpr const char *WROTE_PREFIX = "Wrote file successfully: ";

std::optional<File> decodeChangedFile(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  try {
    ObjectDecoder fields(value);
    File out;
    out.file = fields.required<std::string>("file");
    const auto status = fields.optional<Status>("status");
    out.status = status.value_or(Status::modified);
    out.additions = fields.optional<double>("additions");
    out.deletions = fields.optional<double>("deletions");
    out.patch = fields.optional<std::string>("patch");
    return out;
  } catch (const DecodeFailure &) {
    return std::nullopt;
  }
}

struct WriteArgs {
  std::string path;
  std::string content;
};

std::optional<WriteArgs> decodeWrite(const Json &input) {
  if (!input.is_object()) return std::nullopt;
  try {
    ObjectDecoder fields(input);
    WriteArgs out;
    out.path = fields.required<std::string>("path");
    out.content = fields.required<std::string>("content");
    return out;
  } catch (const DecodeFailure &) {
    return std::nullopt;
  }
}

struct OutputMatch {
  bool created = false;
  std::string file;
};

// Mirrors `/^(Created|Wrote) file successfully: (.+)$/`: the dot does not
// match JavaScript line terminators, including U+2028 and U+2029.
std::optional<OutputMatch> matchOutput(std::string_view output) {
  bool created = false;
  std::string_view rest;
  const std::string_view createdPrefix(CREATED_PREFIX);
  const std::string_view wrotePrefix(WROTE_PREFIX);
  if (output.substr(0, createdPrefix.size()) == createdPrefix) {
    created = true;
    rest = output.substr(createdPrefix.size());
  } else if (output.substr(0, wrotePrefix.size()) == wrotePrefix) {
    rest = output.substr(wrotePrefix.size());
  } else {
    return std::nullopt;
  }
  if (rest.empty()) return std::nullopt;
  if (rest.find_first_of("\n\r") != std::string_view::npos) return std::nullopt;
  if (rest.find("\xE2\x80\xA8") != std::string_view::npos || rest.find("\xE2\x80\xA9") != std::string_view::npos) {
    return std::nullopt;
  }
  return OutputMatch{created, std::string(rest)};
}

double lines(const std::string &text) {
  if (text.empty()) return 0;
  int64_t count = 1;
  for (std::size_t index = text.find('\n'); index != std::string::npos; index = text.find('\n', index + 1)) {
    ++count;
  }
  return static_cast<double>(count - (text.back() == '\n' ? 1 : 0));
}

}  // namespace

Collector::Collector(std::function<void()> changedCallback, std::optional<State> restored)
    : changed(std::move(changedCallback)) {
  if (restored) {
    entries = restored->files;
    budget = restored->budget;
  }
}

Collector make(std::function<void()> changed, std::optional<State> restored) {
  return Collector(std::move(changed), std::move(restored));
}

void Collector::record(const File &recorded) {
  if (entries.size() >= MAX_FILES) return;

  File counts = recorded;
  counts.patch.reset();
  if (!recorded.patch) {
    entries.push_back(std::move(counts));
    return;
  }

  const double size = static_cast<double>(recorded.patch->size());
  if (size > budget) {
    entries.push_back(std::move(counts));
    return;
  }
  budget -= size;
  entries.push_back(recorded);
}

std::vector<File> Collector::files() const { return entries; }

State Collector::state() const { return State{entries, budget}; }

void Collector::notifyChanged() const {
  if (changed) changed();
}

void record(Collector *collector, const File &change) {
  if (!collector) return;
  collector->record(change);
  collector->notifyChanged();
}

void written(Collector *collector, const Target &target, Status status,
             const std::optional<file_diff::Info> &preview) {
  if (status == Status::modified && preview && preview->additions == 0 && preview->deletions == 0) return;
  if (preview) {
    record(collector, File{target.resource, status, static_cast<double>(preview->additions),
                           static_cast<double>(preview->deletions), preview->patch});
    return;
  }
  record(collector, File{target.resource, status, std::nullopt, std::nullopt, std::nullopt});
}

void appended(Collector *collector, const Target &target, Status status, const std::optional<std::string> &text) {
  if (!text) {
    record(collector, File{target.resource, status, std::nullopt, std::nullopt, std::nullopt});
    return;
  }
  record(collector, File{target.resource, status, lines(*text), 0.0, std::nullopt});
}

std::vector<File> changes(const std::string &tool, const Json &input, const tool::Result &result) {
  if (tool == "edit" || tool == "patch") {
    std::vector<File> out;
    if (!result.metadata) return out;
    const auto found = result.metadata->find("files");
    if (found == result.metadata->end() || !found->second.is_array()) return out;
    for (const Json &value : found->second) {
      auto decoded = decodeChangedFile(value);
      if (decoded) out.push_back(std::move(*decoded));
    }
    return out;
  }
  if (tool != "write") return {};

  const auto args = decodeWrite(input);
  if (!args) return {};
  if (!result.output || !result.output->is_string()) return {};
  const auto match = matchOutput(result.output->get_ref<const std::string &>());
  if (!match) return {};

  if (!match->created) {
    return {File{match->file, Status::modified, std::nullopt, std::nullopt, std::nullopt}};
  }
  const file_diff::Info diff = tool_file_diff::fileDiff(match->file, "", args->content, Status::added);
  return {File{match->file, Status::added, static_cast<double>(diff.additions), 0.0, diff.patch}};
}

tool::Result around(Collector &collector, const std::string &tool, const Json &input, const tool::Result &result) {
  const std::vector<File> found = changes(tool, input, result);
  for (const File &change : found) collector.record(change);
  if (!found.empty()) collector.notifyChanged();
  return result;
}

}  // namespace lazycode::schema::codemode_diffs

namespace lazycode::schema {
namespace diffs = codemode_diffs;

diffs::File Codec<diffs::File>::decode(const Json &value) {
  ObjectDecoder fields(value);
  diffs::File out;
  out.file = fields.required<std::string>("file");
  out.status = fields.required<diffs::Status>("status");
  out.additions = fields.optional<double>("additions");
  out.deletions = fields.optional<double>("deletions");
  out.patch = fields.optional<std::string>("patch");
  return out;
}

Json Codec<diffs::File>::encode(const diffs::File &value) {
  Json out = Json::object();
  out["file"] = value.file;
  out["status"] = std::string(file_diff::toString(value.status));
  put(out, "additions", value.additions);
  put(out, "deletions", value.deletions);
  put(out, "patch", value.patch);
  return out;
}

diffs::State Codec<diffs::State>::decode(const Json &value) {
  ObjectDecoder fields(value);
  diffs::State out;
  out.files = fields.required<std::vector<diffs::File>>("files");
  out.budget = fields.required<double>("budget");
  return out;
}

Json Codec<diffs::State>::encode(const diffs::State &value) {
  Json out = Json::object();
  out["files"] = encodeValue<std::vector<diffs::File>>(value.files);
  out["budget"] = value.budget;
  return out;
}

}  // namespace lazycode::schema
