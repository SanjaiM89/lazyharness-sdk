#include "schema/config_formatter_plugin.hpp"

#include <map>
#include <optional>
#include <string>
#include <variant>

namespace lazycode::schema::config_formatter_plugin {

namespace {

using Entries = std::map<std::string, config::formatter::Entry>;

void mergeEntry(config::formatter::Entry &into, const config::formatter::Entry &item) {
  if (item.disabled) into.disabled = item.disabled;
  if (item.command) into.command = item.command;
  if (item.extensions) into.extensions = item.extensions;
  // environment always exists on the merged object, merging over any
  // environment supplied by an earlier entry.
  std::map<std::string, std::string> environment;
  if (into.environment) environment = *into.environment;
  if (item.environment) {
    for (const auto &[key, value] : *item.environment) environment[key] = value;
  }
  into.environment = std::move(environment);
}

}  // namespace

std::optional<config::formatter::Info> resolve(const std::vector<config::Entry> &entries) {
  std::optional<config::formatter::Info> result;
  for (const config::Entry &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document || !document->info.formatter) continue;
    const config::formatter::Info &formatter = *document->info.formatter;
    if (const auto *toggle = std::get_if<bool>(&formatter)) {
      result = *toggle;
      continue;
    }
    Entries merged;
    if (result) {
      if (const auto *existing = std::get_if<Entries>(&*result)) merged = *existing;
    }
    for (const auto &[name, item] : std::get<Entries>(formatter)) {
      auto found = merged.find(name);
      if (found == merged.end()) {
        config::formatter::Entry out;
        mergeEntry(out, item);
        merged.emplace(name, std::move(out));
      } else {
        mergeEntry(found->second, item);
      }
    }
    result = std::move(merged);
  }
  return result;
}

}  // namespace lazycode::schema::config_formatter_plugin
