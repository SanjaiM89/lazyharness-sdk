#include "schema/reference_instructions.hpp"

#include <algorithm>
#include <utility>

namespace lazycode::schema::reference_instructions {

namespace {

std::string joinLines(const std::vector<std::string> &lines) {
  std::string out;
  for (size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out.push_back('\n');
    out += lines[index];
  }
  return out;
}

}  // namespace

std::vector<std::string> entries(const std::vector<Summary> &references) {
  std::vector<std::string> lines;
  for (const Summary &reference : references) {
    lines.push_back("  <reference>");
    lines.push_back("    <name>" + reference.name + "</name>");
    lines.push_back("    <path>" + reference.path + "</path>");
    if (reference.description) {
      lines.push_back("    <description>" + *reference.description + "</description>");
    }
    lines.push_back("  </reference>");
  }
  return lines;
}

std::string render(const std::vector<Summary> &references) {
  std::vector<std::string> lines;
  lines.push_back("Project references provide additional directories that can be accessed when relevant.");
  lines.push_back("<available_references>");
  for (const std::string &line : entries(references)) lines.push_back(line);
  lines.push_back("</available_references>");
  return joinLines(lines);
}

std::string update(const std::vector<Summary> &previous, const std::vector<Summary> &current) {
  static const auto apply = ::lazycode::util::instructions::listUpdate<Summary>(
      [](const Summary &reference) { return reference.name; },
      [](const Summary &before, const Summary &after) {
        return before.path != after.path || before.description != after.description;
      },
      entries, render,
      "The available project references have changed. This list supersedes the previous reference list.",
      "New project references are available in addition to those previously listed:",
      "The following project references have changed. Each entry replaces the previously listed reference with the "
      "same name:",
      [](const std::string &names) {
        return "The following project references are no longer available and must not be used: " + names + ".";
      });
  return apply(previous, current);
}

::lazycode::util::instructions::List load(
    const std::vector<::lazycode::schema::reference::Info> &references) {
  std::vector<Summary> available;
  for (const ::lazycode::schema::reference::Info &reference : references) {
    if (!reference.description.has_value()) continue;
    available.push_back(Summary{reference.name, reference.path, reference.description});
  }
  std::stable_sort(available.begin(), available.end(),
                   [](const Summary &left, const Summary &right) { return left.name < right.name; });

  ::lazycode::util::instructions::Definition<std::vector<Summary>> definition{
      .key = "core/reference-guidance",
      .read =
          [available = std::move(available)]() -> ::lazycode::util::instructions::ReadValue<std::vector<Summary>> {
        if (available.empty()) return ::lazycode::util::instructions::removed;
        return available;
      },
      .initial = render,
      .changed = update,
      .removed =
          [](const std::vector<Summary> &) -> std::optional<std::string> {
        return "Project reference guidance is no longer available. Do not use previously listed references.";
      },
  };
  return ::lazycode::util::instructions::make(std::move(definition));
}

::lazycode::util::instructions::List Service::load() const { return reference_instructions::load(list()); }

}  // namespace lazycode::schema::reference_instructions

namespace lazycode::schema {
namespace ri = reference_instructions;

ri::Summary Codec<ri::Summary>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ri::Summary out;
  out.name = fields.required<std::string>("name");
  out.path = fields.required<std::string>("path");
  out.description = fields.optional<std::string>("description");
  return out;
}

Json Codec<ri::Summary>::encode(const ri::Summary &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["path"] = value.path;
  put(out, "description", value.description);
  return out;
}

}  // namespace lazycode::schema
