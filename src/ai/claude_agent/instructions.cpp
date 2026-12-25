#include "ai/claude_agent/instructions.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazycode::ai::claude_agent::instructions {

namespace {

struct Source {
  std::string key;
  std::string text;
};

// Mirrors the optional metadata decode: every shape must match a struct whose
// experimental.instructions entries carry string key and text fields.
std::optional<std::vector<Source>> parseSources(const lazycode::ai::schema::SystemPart &part) {
  if (!part.metadata) return std::nullopt;
  const auto experimental = part.metadata->find("experimental");
  if (experimental == part.metadata->end() || !experimental->second.is_object()) return std::nullopt;
  const auto sourcesJson = experimental->second.find("instructions");
  if (sourcesJson == experimental->second.end() || !sourcesJson->is_array()) return std::nullopt;

  std::vector<Source> sources;
  for (const auto &entry : *sourcesJson) {
    if (!entry.is_object()) return std::nullopt;
    const auto key = entry.find("key");
    const auto text = entry.find("text");
    if (key == entry.end() || text == entry.end() || !key->is_string() || !text->is_string()) return std::nullopt;
    sources.push_back(Source{key->get<std::string>(), text->get<std::string>()});
  }
  return sources;
}

}  // namespace

bool suppliedByClaude(std::string_view key) { return key == "core/date" || key == "core/environment"; }

std::string fromSystem(const std::vector<lazycode::ai::schema::SystemPart> &system) {
  std::vector<std::string> texts;
  for (std::size_t index = 1; index < system.size(); ++index) {
    const auto &part = system[index];
    const auto sources = parseSources(part);
    if (!sources) {
      texts.push_back(part.text);
      continue;
    }
    for (const Source &source : *sources) {
      if (suppliedByClaude(source.key)) continue;
      texts.push_back(source.text);
    }
  }

  std::string out;
  for (std::size_t index = 0; index < texts.size(); ++index) {
    if (index != 0) out += "\n\n";
    out += texts[index];
  }
  return out;
}

}  // namespace lazycode::ai::claude_agent::instructions
