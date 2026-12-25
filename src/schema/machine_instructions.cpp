#include "schema/machine_instructions.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lazycode::schema::machine_instructions {

namespace {

constexpr const char *NEEDS_YOU = "can't be used until someone acts on that machine or this server";
constexpr const char *REPLACED =
    "The available machines have changed. This list supersedes the previous available machines list.";

std::vector<std::string> names(const std::vector<Entry> &entries, Availability availability) {
  std::vector<std::string> out;
  for (const Entry &entry : entries) {
    if (entry.availability == availability) out.push_back(entry.name);
  }
  return out;
}

std::string joinComma(const std::vector<std::string> &values) {
  std::string out;
  for (size_t index = 0; index < values.size(); ++index) {
    if (index != 0) out += ", ";
    out += values[index];
  }
  return out;
}

std::vector<std::string> entries(const std::vector<Entry> &items) {
  std::vector<std::string> lines;
  for (const Entry &entry : items) {
    if (entry.availability == Availability::usable) {
      lines.push_back(entry.name);
    } else {
      lines.push_back(entry.name + " (" + NEEDS_YOU + ")");
    }
  }
  return lines;
}

}  // namespace

std::string_view toString(Availability value) {
  switch (value) {
    case Availability::usable:
      return "usable";
    case Availability::needsYou:
      return "needs-you";
  }
  return "usable";
}

std::string render(const std::vector<Entry> &items) {
  const std::vector<std::string> usable = names(items, Availability::usable);
  const std::vector<std::string> blocked = names(items, Availability::needsYou);
  std::vector<std::string> lines;
  if (!usable.empty()) {
    lines.push_back("Other machines are available: " + joinComma(usable) + ".");
    lines.push_back("Name one in a path, as in " + usable.front() +
                    ":/work/file, for the read, write, edit and patch tools, and as the shell tool's workdir to run "
                    "a command there. Only these listed machines can be named in paths; use the shell tool (such as "
                    "ssh) for any other host. A machine path is absolute or starts with ~/ for that machine's home. "
                    "grep and glob cannot search another machine; run a search command there with the shell tool "
                    "instead. A machine may be offline; the tool says so when it is.");
  }
  if (!blocked.empty()) lines.push_back("These machines " + std::string(NEEDS_YOU) + ": " + joinComma(blocked) + ".");
  std::string out;
  for (size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out += "\n";
    out += lines[index];
  }
  return out;
}

std::string update(const std::vector<Entry> &previous, const std::vector<Entry> &current) {
  static const auto delta = ::lazycode::util::instructions::listUpdate<Entry>(
      [](const Entry &entry) { return entry.name; },
      [](const Entry &before, const Entry &after) { return before.availability != after.availability; }, entries,
      render, REPLACED, "New machines are available in addition to those previously listed:",
      "The following machines have changed. Each entry replaces the previously listed machine with the same name:",
      [](const std::string &names) {
        return "The following machines are no longer available and must not be used: " + names + ".";
      });
  if (names(previous, Availability::usable).empty() && !names(current, Availability::usable).empty()) {
    return std::string(REPLACED) + "\n" + render(current);
  }
  return delta(previous, current);
}

::lazycode::util::instructions::List load(const std::vector<Entry> &items) {
  ::lazycode::util::instructions::Definition<std::vector<Entry>> definition{
      .key = "core/machines/v2",
      .read =
          [items]() -> ::lazycode::util::instructions::ReadValue<std::vector<Entry>> {
        if (items.empty()) return ::lazycode::util::instructions::removed;
        return items;
      },
      .initial = render,
      .changed = update,
      .removed =
          [](const std::vector<Entry> &) -> std::optional<std::string> {
        return "Other machines are no longer available. Do not use any previously listed machine.";
      },
  };
  return ::lazycode::util::instructions::make(std::move(definition));
}

}  // namespace lazycode::schema::machine_instructions

namespace lazycode::schema {
namespace mi = machine_instructions;

mi::Entry Codec<mi::Entry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mi::Entry out;
  out.name = fields.required<std::string>("name");
  const std::string availability = fields.required<std::string>("availability");
  if (availability == "usable") {
    out.availability = mi::Availability::usable;
  } else if (availability == "needs-you") {
    out.availability = mi::Availability::needsYou;
  } else {
    fields.fail("availability", "expected usable or needs-you");
  }
  return out;
}

Json Codec<mi::Entry>::encode(const mi::Entry &value) {
  return Json{{"name", value.name}, {"availability", mi::toString(value.availability)}};
}

}  // namespace lazycode::schema
