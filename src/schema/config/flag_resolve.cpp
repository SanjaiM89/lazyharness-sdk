#include "schema/config/flag_resolve.hpp"

#include <cctype>

#include "schema/config/flag.hpp"

namespace lazycode::schema::config::flag_resolve {

std::string_view toString(Source source) {
  switch (source) {
    case Source::env:
      return "env";
    case Source::config:
      return "config";
    case Source::default_:
      return "default";
  }
  return "default";
}

namespace {

// Any other channel, such as a release or a branch preview build, keeps flags off so none turns on by accident.
bool onByDefault(const std::string &channel) { return channel == "local" || channel == "dev"; }

std::string trim(const std::string &value) {
  size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) ++start;
  size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
  return value.substr(start, end - start);
}

const config::Document *lastDocument(const std::vector<config::Entry> &entries,
                                     bool (*matches)(const config::Document &)) {
  for (auto item = entries.rbegin(); item != entries.rend(); ++item) {
    const auto *document = std::get_if<config::Document>(&*item);
    if (document != nullptr && matches(*document)) return document;
  }
  return nullptr;
}

}  // namespace

std::map<std::string, State> resolve(const Input &input) {
  std::map<std::string, bool, std::less<>> env;
  const std::string overrides = input.overrides.value_or("");
  size_t start = 0;
  while (start <= overrides.size()) {
    const size_t comma = overrides.find(',', start);
    const std::string raw = comma == std::string::npos ? overrides.substr(start) : overrides.substr(start, comma - start);
    const std::string item = trim(raw);
    if (!item.empty()) {
      if (item.front() == '-') {
        env[item.substr(1)] = false;
      } else {
        env[item] = true;
      }
    }
    if (comma == std::string::npos) break;
    start = comma + 1;
  }

  const auto all = env.find(flag::wildcard);
  const bool allEnabled = all != env.end() && all->second;

  const auto *experimental = lastDocument(input.entries, [](const config::Document &document) {
    return document.info.experimental.has_value();
  });
  const auto *allFlagsDocument = lastDocument(input.entries, [](const config::Document &document) {
    return document.info.experimental.has_value() && document.info.experimental->all_flags.has_value();
  });
  const bool allFlags =
      allFlagsDocument != nullptr && allFlagsDocument->info.experimental->all_flags.value_or(false);

  std::map<std::string, State> result;
  for (const auto &[key, description] : flag::registry()) {
    (void)description;
    if (flag::localOnly(key) && !onByDefault(input.channel)) {
      result.emplace(key, State{false, Source::default_});
      continue;
    }
    const bool optInOnly = flag::optInOnly(key);

    std::optional<bool> overrideValue;
    const auto envEntry = env.find(key);
    if (envEntry != env.end()) {
      overrideValue = envEntry->second;
    } else if (allEnabled && !optInOnly) {
      overrideValue = true;
    }

    std::optional<bool> configuredValue;
    if (experimental != nullptr) {
      const auto &flags = experimental->info.experimental->flags;
      const auto flagEntry = flags.find(key);
      if (flagEntry != flags.end()) configuredValue = flagEntry->second;
    }
    if (!configuredValue.has_value() && allFlags && !optInOnly) configuredValue = true;

    if (overrideValue.has_value()) {
      result.emplace(key, State{*overrideValue, Source::env});
    } else if (configuredValue.has_value()) {
      result.emplace(key, State{*configuredValue, Source::config});
    } else {
      result.emplace(key, State{!optInOnly && onByDefault(input.channel), Source::default_});
    }
  }
  return result;
}

}  // namespace lazycode::schema::config::flag_resolve
