#include "schema/skill_instructions.hpp"

#include <algorithm>
#include <utility>

namespace lazycode::schema::skill_instructions {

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

std::vector<std::string> entries(const std::vector<Summary> &skills) {
  std::vector<std::string> lines;
  for (const Summary &skill : skills) {
    lines.push_back("  <skill>");
    lines.push_back("    <id>" + skill.id + "</id>");
    lines.push_back("    <name>" + skill.name + "</name>");
    lines.push_back("    <description>" + skill.description + "</description>");
    lines.push_back("  </skill>");
  }
  return lines;
}

std::string render(const std::vector<Summary> &skills) {
  std::vector<std::string> lines;
  lines.push_back("Skills provide specialized instructions and workflows for specific tasks.");
  lines.push_back("Use the skill tool to load a skill when a task matches its description.");
  lines.push_back(
      "The user may also invoke a skill directly. When that happens, its instructions appear in the conversation as a "
      "<skill_content> block, the same shape the skill tool returns. A skill that is already present this way does not "
      "need to be invoked again.");
  if (skills.empty()) {
    lines.push_back("No skills are currently available.");
  } else {
    lines.push_back("<available_skills>");
    for (const std::string &line : entries(skills)) lines.push_back(line);
    lines.push_back("</available_skills>");
  }
  return joinLines(lines);
}

std::string update(const std::vector<Summary> &previous, const std::vector<Summary> &current) {
  static const auto apply = ::lazycode::util::instructions::listUpdate<Summary>(
      [](const Summary &skill) { return skill.id; },
      [](const Summary &before, const Summary &after) {
        return before.name != after.name || before.description != after.description;
      },
      entries, render,
      "The available skills have changed. This list supersedes the previous available skills list.",
      "New skills are available in addition to those previously listed:",
      "The following skills have changed. Each entry replaces the previously listed skill with the same ID:",
      [](const std::string &ids) {
        return "The following skill IDs are no longer available and must not be used: " + ids + ".";
      });
  return apply(previous, current);
}

::lazycode::util::instructions::List load(
    const std::vector<::lazycode::schema::skill::Info> &skills,
    const permission_policy::Policy &policy) {
  std::vector<Summary> summaries;
  for (const ::lazycode::schema::skill::Info &skill :
       ::lazycode::schema::skill::available(skills, policy)) {
    if (!skill.description.has_value() || skill.autoinvoke == std::optional<bool>(false)) continue;
    summaries.push_back(Summary{skill.id, skill.name, *skill.description});
  }
  std::stable_sort(summaries.begin(), summaries.end(),
                   [](const Summary &left, const Summary &right) { return left.id < right.id; });

  ::lazycode::util::instructions::Definition<std::vector<Summary>> definition{
      .key = "core/skill-guidance",
      .read =
          [available = std::move(summaries)]() -> ::lazycode::util::instructions::ReadValue<std::vector<Summary>> {
        if (available.empty()) return ::lazycode::util::instructions::removed;
        return available;
      },
      .initial = render,
      .changed = update,
      .removed =
          [](const std::vector<Summary> &) -> std::optional<std::string> {
        return "Skill guidance is no longer available. Do not use any previously listed skill.";
      },
  };
  return ::lazycode::util::instructions::make(std::move(definition));
}

::lazycode::util::instructions::List Service::load(const permission_policy::Policy &policy) const {
  return skill_instructions::load(list(), policy);
}

}  // namespace lazycode::schema::skill_instructions

namespace lazycode::schema {
namespace si = skill_instructions;

si::Summary Codec<si::Summary>::decode(const Json &value) {
  ObjectDecoder fields(value);
  si::Summary out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.description = fields.required<std::string>("description");
  return out;
}

Json Codec<si::Summary>::encode(const si::Summary &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["name"] = value.name;
  out["description"] = value.description;
  return out;
}

}  // namespace lazycode::schema
