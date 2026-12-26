#include "schema/vcs_patch.hpp"

#include <cctype>

#include "schema/tool_file_diff.hpp"

namespace lazycode::schema::vcs_patch {
namespace {

// JavaScript `.` does not match U+2028/U+2029 either; treat their UTF-8 bytes
// as line terminators when capturing a regex line body.
std::size_t terminatorWidth(const std::string &text, std::size_t index) {
  const unsigned char c = static_cast<unsigned char>(text[index]);
  if (c == '\n' || c == '\r') return 1;
  if (c == 0xE2 && index + 2 < text.size()) {
    const unsigned char b = static_cast<unsigned char>(text[index + 1]);
    const unsigned char d = static_cast<unsigned char>(text[index + 2]);
    if (b == 0x80 && (d == 0xA8 || d == 0xA9)) return 3;
  }
  return 0;
}

std::vector<std::size_t> lineStarts(const std::string &text) {
  std::vector<std::size_t> starts{0};
  std::size_t index = 0;
  while (index < text.size()) {
    const std::size_t width = terminatorWidth(text, index);
    if (width > 0) {
      index += width;
      starts.push_back(index);
    } else {
      ++index;
    }
  }
  return starts;
}

// Equivalent to JS multiline `/^<prefix>(.+)$/` first match capture.
std::optional<std::string> captureLine(const std::string &text, const std::string &prefix) {
  for (const std::size_t start : lineStarts(text)) {
    if (start + prefix.size() > text.size() || text.compare(start, prefix.size(), prefix) != 0) continue;
    std::size_t end = start + prefix.size();
    const std::size_t begin = end;
    while (end < text.size() && terminatorWidth(text, end) == 0) ++end;
    if (end > begin) return text.substr(begin, end - begin);
  }
  return std::nullopt;
}

std::string trimStart(const std::string &value) {
  std::size_t index = 0;
  while (index < value.size() && std::isspace(static_cast<unsigned char>(value[index]))) ++index;
  return value.substr(index);
}

bool startsWith(const std::string &value, const std::string &prefix) {
  return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

bool FileChunks::contains(const std::string &file) const {
  for (const auto &entry : entries) {
    if (entry.first == file) return true;
  }
  return false;
}

std::optional<std::string> FileChunks::get(const std::string &file) const {
  for (const auto &entry : entries) {
    if (entry.first == file) return entry.second;
  }
  return std::nullopt;
}

std::string emptyPatch(const std::string &file) {
  return tool_file_diff::formatPatch(tool_file_diff::structuredPatch(file, file, "", "", 0));
}

std::string addPatch(const std::string &file, const std::string &content) {
  return tool_file_diff::formatPatch(tool_file_diff::structuredPatch(file, file, "", content, 0));
}

std::string deletePatch(const std::string &file, const std::string &content) {
  return tool_file_diff::formatPatch(tool_file_diff::structuredPatch(file, file, content, "", 0));
}

Count countPatch(const std::string &patch) {
  Count result;
  std::size_t start = 0;
  while (true) {
    const std::size_t end = patch.find('\n', start);
    const std::string line = patch.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (line.rfind("+", 0) == 0 && line.rfind("+++", 0) != 0) {
      ++result.additions;
    } else if (line.rfind("-", 0) == 0 && line.rfind("---", 0) != 0) {
      ++result.deletions;
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return result;
}

std::optional<std::string> parseQuotedPath(const std::string &value, std::size_t *endOut) {
  std::string out;
  for (std::size_t idx = 1; idx < value.size(); ++idx) {
    const char ch = value[idx];
    if (ch == '"') {
      if (endOut) *endOut = idx + 1;
      return out;
    }
    if (ch != '\\') {
      out += ch;
      continue;
    }
    ++idx;
    if (idx >= value.size()) break;
    const char next = value[idx];
    if (next == 't') {
      out += '\t';
    } else if (next == 'n') {
      out += '\n';
    } else if (next == 'r') {
      out += '\r';
    } else if (next == '"' || next == '\\') {
      out += next;
    } else {
      out += next;
    }
  }
  return std::nullopt;
}

std::string parsePathToken(const std::string &value) {
  if (value.empty() || value.front() != '"') {
    const std::size_t tab = value.find('\t');
    return tab == std::string::npos ? value : value.substr(0, tab);
  }
  auto parsed = parseQuotedPath(value);
  return parsed ? *parsed : value;
}

std::optional<std::string> fileFromDiffPath(const std::optional<std::string> &value) {
  if (!value || value->empty() || *value == "/dev/null") return std::nullopt;
  const std::string file = parsePathToken(*value);
  if (startsWith(file, "a/") || startsWith(file, "b/")) return file.substr(2);
  return file;
}

std::optional<std::string> fileFromGitHeader(const std::string &header) {
  if (!header.empty() && header.front() == '"') {
    std::size_t firstEnd = 0;
    auto first = parseQuotedPath(header, &firstEnd);
    if (!first) return std::nullopt;
    const std::string second = trimStart(header.substr(firstEnd));
    if (second.empty()) return std::nullopt;
    if (second.front() != '"') return fileFromDiffPath(second);
    auto quoted = parseQuotedPath(second);
    if (!quoted) return std::nullopt;
    return fileFromDiffPath(*quoted);
  }
  const std::size_t separator = header.find(" b/");
  if (separator == std::string::npos) return std::nullopt;
  return fileFromDiffPath(header.substr(separator + 1));
}

std::optional<std::string> fileFromPatchChunk(const std::string &chunk) {
  const auto next = captureLine(chunk, "+++ ");
  const auto before = captureLine(chunk, "--- ");
  auto file = fileFromDiffPath(next);
  if (!file) file = fileFromDiffPath(before);
  if (file && !file->empty()) return file;

  const auto header = captureLine(chunk, "diff --git ");
  return fileFromGitHeader(header.value_or(""));
}

std::vector<std::string> splitGitPatch(const Patch &patch) {
  std::vector<std::size_t> starts;
  for (const std::size_t start : lineStarts(patch.text)) {
    if (startsWith(patch.text.substr(start), "diff --git ")) starts.push_back(start);
  }
  std::vector<std::string> chunks;
  chunks.reserve(starts.size());
  for (std::size_t index = 0; index < starts.size(); ++index) {
    const std::size_t begin = starts[index];
    const std::size_t end = index + 1 < starts.size() ? starts[index + 1] : patch.text.size();
    chunks.push_back(patch.text.substr(begin, end - begin));
  }
  if (!patch.truncated) return chunks;
  if (!chunks.empty()) chunks.pop_back();
  return chunks;
}

FileChunks chunksByFile(const Patch &patch,
                        const std::function<std::optional<std::string>(int index)> &fallback) {
  FileChunks result;
  const std::vector<std::string> chunks = splitGitPatch(patch);
  for (int index = 0; index < static_cast<int>(chunks.size()); ++index) {
    auto file = fileFromPatchChunk(chunks[static_cast<std::size_t>(index)]);
    if (!file && fallback) file = fallback(index);
    if (!file || file->empty()) continue;
    bool found = false;
    for (auto &entry : result.entries) {
      if (entry.first == *file) {
        entry.second += chunks[static_cast<std::size_t>(index)];
        found = true;
        break;
      }
    }
    if (!found) result.entries.emplace_back(*file, chunks[static_cast<std::size_t>(index)]);
  }
  return result;
}

}  // namespace lazycode::schema::vcs_patch
