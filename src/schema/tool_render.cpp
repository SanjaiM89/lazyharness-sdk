#include "schema/tool_render.hpp"

#include <cstddef>
#include <string>

#include "schema/ripgrep.hpp"
#include "util/js_text.hpp"

namespace lazycode::schema::tool_render {
namespace {

std::string truncationNotice(std::size_t shown) {
  return "(Results are truncated: showing first " + std::to_string(shown) +
         " results. Consider using a more specific path or pattern.)";
}

std::string matchNote(const filesystem::Match &match) {
  const std::size_t count = match.submatches.size();
  if (count < 2 || lazycode::util::jsLength(match.text) <= ripgrep::MAX_LINE_CHARS) return "";
  const std::string shown = count < ripgrep::MAX_SUBMATCHES ? std::to_string(count)
                                                            : std::to_string(ripgrep::MAX_SUBMATCHES) + "+";
  return " (" + shown + " matches, showing the first)";
}

}  // namespace

std::string globModelContent(const std::vector<filesystem::Entry> &entries, bool truncated) {
  std::vector<std::string> lines;
  if (entries.empty()) {
    lines.push_back("No files found");
  } else {
    lines.reserve(entries.size());
    for (const auto &entry : entries) lines.push_back(entry.path);
  }
  if (truncated) {
    lines.push_back("");
    lines.push_back(truncationNotice(entries.size()));
  }
  std::string out;
  for (std::size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out.push_back('\n');
    out += lines[index];
  }
  return out;
}

GrepRendered grepRender(const std::vector<filesystem::Match> &matches, bool truncated, std::int64_t maxBytes) {
  std::vector<std::string> lines;
  if (matches.empty()) {
    lines.push_back("No matches found");
  } else {
    lines.push_back("Found " + std::to_string(matches.size()) + " matches");
  }
  const std::string fullNotice = truncationNotice(matches.size());
  const std::int64_t budget = maxBytes - static_cast<std::int64_t>(fullNotice.size() + 2);
  std::int64_t bytes = static_cast<std::int64_t>(lines[0].size());
  std::string current;
  std::size_t shown = 0;
  for (const auto &match : matches) {
    std::vector<std::string> next;
    if (current != match.entry.path) {
      if (!current.empty()) next.push_back("");
      next.push_back(match.entry.path + ":");
    }
    next.push_back("  Line " + std::to_string(match.line) + matchNote(match) + ": " + match.text);
    std::int64_t size = 0;
    for (const auto &line : next) size += static_cast<std::int64_t>(line.size()) + 1;
    if (bytes + size > budget) break;
    bytes += size;
    for (auto &line : next) lines.push_back(std::move(line));
    current = match.entry.path;
    ++shown;
  }
  const bool cut = truncated || shown < matches.size();
  if (cut) {
    lines.push_back("");
    lines.push_back(truncationNotice(shown));
  }
  std::string content;
  for (std::size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) content.push_back('\n');
    content += lines[index];
  }
  return GrepRendered{std::move(content), cut};
}

std::string grepModelContent(const std::vector<filesystem::Match> &matches, bool truncated,
                             std::int64_t maxBytes) {
  return grepRender(matches, truncated, maxBytes).content;
}

}  // namespace lazycode::schema::tool_render
