#include "util/patch.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <stdexcept>

#include <utf8proc.h>

#include "util/bom.hpp"

namespace lazycode::util::patch {
namespace {

bool isAsciiSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

std::string trimLeft(std::string_view value) {
  size_t start = 0;
  while (start < value.size() && isAsciiSpace(value[start])) start++;
  return std::string(value.substr(start));
}

std::string trimRight(std::string_view value) {
  size_t end = value.size();
  while (end > 0 && isAsciiSpace(value[end - 1])) end--;
  return std::string(value.substr(0, end));
}

std::string trim(std::string_view value) { return trimLeft(trimRight(value)); }

std::vector<std::string> splitLines(std::string_view text) {
  std::vector<std::string> lines;
  size_t start = 0;
  for (size_t index = 0; index <= text.size(); index++) {
    if (index == text.size() || text[index] == '\n') {
      lines.emplace_back(text.substr(start, index - start));
      start = index + 1;
    }
  }
  return lines;
}

std::string joinLines(const std::vector<std::string> &lines, std::string_view separator) {
  std::string out;
  for (size_t index = 0; index < lines.size(); index++) {
    if (index > 0) out += separator;
    out += lines[index];
  }
  return out;
}

bool isBoundary(const std::string &line) {
  return line == "*** End Patch" || line.starts_with("*** Add File: ") || line.starts_with("*** Delete File: ") ||
         line.starts_with("*** Update File: ");
}

// Heredoc unwrapping: `cat <<'EOF' ... EOF` keeps only the body.
std::string stripHeredoc(std::string_view input) {
  // ^(?:cat\s+)?<<(['"]?)(\w+)\1\s*\n([\s\S]*?)\n\2\s*$
  size_t position = 0;
  if (input.starts_with("cat")) {
    position = 3;
    while (position < input.size() && isAsciiSpace(input[position])) position++;
  }
  if (input.substr(position, 2) != "<<") return std::string(input);
  position += 2;
  char quote = 0;
  if (position < input.size() && (input[position] == '\'' || input[position] == '"')) {
    quote = input[position];
    position++;
  }
  const size_t wordStart = position;
  while (position < input.size() &&
         (std::isalnum(static_cast<unsigned char>(input[position])) || input[position] == '_'))
    position++;
  const std::string word(input.substr(wordStart, position - wordStart));
  if (word.empty()) return std::string(input);
  if (quote) {
    if (position >= input.size() || input[position] != quote) return std::string(input);
    position++;
  }
  while (position < input.size() && isAsciiSpace(input[position]) && input[position] != '\n') position++;
  if (position >= input.size() || input[position] != '\n') return std::string(input);
  position++;
  const size_t bodyStart = position;
  // The closing line holds exactly the word, and only whitespace may follow it.
  size_t closing = std::string_view::npos;
  size_t lineStart = bodyStart;
  while (lineStart <= input.size()) {
    size_t lineEnd = input.find('\n', lineStart);
    if (lineEnd == std::string_view::npos) lineEnd = input.size();
    if (trimRight(input.substr(lineStart, lineEnd - lineStart)) == word && trim(input.substr(lineEnd)).empty()) {
      closing = lineStart;
      break;
    }
    if (lineEnd == input.size()) break;
    lineStart = lineEnd + 1;
  }
  if (closing == std::string_view::npos || closing == bodyStart) return std::string(input);
  return std::string(input.substr(bodyStart, closing - bodyStart - 1));
}

struct ParsedAdd {
  std::string content;
  size_t next;
};

struct ParsedUpdate {
  std::vector<UpdateFileChunk> chunks;
  size_t next;
};

std::variant<ParsedAdd, InvalidHunkError> parseAdd(const std::vector<std::string> &lines, size_t start, size_t end,
                                                   const std::string &path) {
  std::string content;
  size_t index = start;
  while (index < end && !isBoundary(trim(lines[index]))) {
    if (!lines[index].starts_with("+")) {
      const std::string line = trim(lines[index]);
      return InvalidHunkError{
          line, static_cast<int64_t>(index) + 1,
          "Invalid Add File line for '" + path + "': expected a line starting with '+', got '" + line + "'"};
    }
    // Every + line is a whole line of the file, so a final empty + line is a
    // blank last line.
    content += lines[index].substr(1) + "\n";
    index++;
  }
  return ParsedAdd{content, index};
}

std::variant<ParsedUpdate, InvalidHunkError> parseUpdate(const std::vector<std::string> &lines, size_t start,
                                                         size_t end, const std::string &path, size_t hunk) {
  std::vector<UpdateFileChunk> chunks;
  size_t index = start;
  bool afterEndOfFile = false;
  while (index < end) {
    const std::string &line = lines[index];
    const std::string updateLine = trimRight(line);
    if (afterEndOfFile) {
      if (updateLine.empty()) {
        index++;
        continue;
      }
      if (updateLine == "@@" || updateLine.starts_with("@@ ")) {
        afterEndOfFile = false;
      } else if (isBoundary(updateLine)) {
        break;
      } else {
        return InvalidHunkError{
            line, static_cast<int64_t>(index) + 1,
            "Expected update hunk to start with a @@ context marker, got: '" + line + "'"};
      }
    }
    if (updateLine == "*** End of File") {
      if (!chunks.empty() && chunks.back().oldLines.empty() && chunks.back().newLines.empty()) {
        return InvalidHunkError{updateLine, static_cast<int64_t>(index) + 1,
                                "Update hunk does not contain any lines"};
      }
      if (!chunks.empty()) {
        chunks.back().endOfFile = true;
        afterEndOfFile = true;
      }
      index++;
      continue;
    }
    if (isBoundary(updateLine)) break;
    if (updateLine == "@@" || updateLine.starts_with("@@ ")) {
      if (!chunks.empty() && chunks.back().oldLines.empty() && chunks.back().newLines.empty()) {
        return InvalidHunkError{
            line, static_cast<int64_t>(index) + 1,
            "Unexpected line found in update hunk: '" + line +
                "'. Every line should start with ' ' (context line), '+' (added line), or '-' (removed line)"};
      }
      UpdateFileChunk chunk;
      if (updateLine != "@@") chunk.changeContext = updateLine.substr(3);
      chunks.push_back(std::move(chunk));
      index++;
      continue;
    }
    if (chunks.empty()) chunks.push_back(UpdateFileChunk{});
    UpdateFileChunk &chunk = chunks.back();
    if (line.empty()) {
      chunk.oldLines.push_back("");
      chunk.newLines.push_back("");
      index++;
      continue;
    }
    if (line.starts_with(" ")) {
      chunk.oldLines.push_back(line.substr(1));
      chunk.newLines.push_back(line.substr(1));
      index++;
      continue;
    }
    if (line.starts_with("-")) {
      chunk.oldLines.push_back(line.substr(1));
      index++;
      continue;
    }
    if (line.starts_with("+")) {
      chunk.newLines.push_back(line.substr(1));
      index++;
      continue;
    }
    const bool populated = !chunk.oldLines.empty() || !chunk.newLines.empty();
    return InvalidHunkError{
        line, static_cast<int64_t>(index) + 1,
        populated
            ? "Expected update hunk to start with a @@ context marker, got: '" + line + "'"
            : "Unexpected line found in update hunk: '" + line +
                  "'. Every line should start with ' ' (context line), '+' (added line), or '-' (removed line)"};
  }
  if (chunks.empty()) {
    return InvalidHunkError{trim(lines[hunk]), static_cast<int64_t>(hunk) + 1,
                            "Update file hunk for path '" + path + "' is empty"};
  }
  const UpdateFileChunk &last = chunks.back();
  if (last.oldLines.empty() && last.newLines.empty()) {
    const std::string line = index < lines.size() ? trim(lines[index]) : "";
    return InvalidHunkError{
        line, static_cast<int64_t>(index) + 1,
        line == "*** End Patch"
            ? "Update hunk does not contain any lines"
            : "Unexpected line found in update hunk: '" + line +
                  "'. Every line should start with ' ' (context line), '+' (added line), or '-' (removed line)"};
  }
  return ParsedUpdate{chunks, index};
}

// --- derive helpers ---------------------------------------------------------

std::string normalize(std::string_view value) {
  std::string trimmed = trim(value);
  // Smart quotes, dashes and wide spaces fold to ASCII.
  static const std::vector<std::pair<std::string, std::string>> folds = {
      {"\xE2\x80\x98", "'"}, {"\xE2\x80\x99", "'"}, {"\xE2\x80\x9A", "'"}, {"\xE2\x80\x9B", "'"},
      {"\xE2\x80\x9C", "\""}, {"\xE2\x80\x9D", "\""}, {"\xE2\x80\x9E", "\""}, {"\xE2\x80\x9F", "\""},
      {"\xE2\x80\x90", "-"}, {"\xE2\x80\x91", "-"}, {"\xE2\x80\x92", "-"}, {"\xE2\x80\x93", "-"},
      {"\xE2\x80\x94", "-"}, {"\xE2\x80\x95", "-"}, {"\xE2\x88\x92", "-"}, {"\xC2\xA0", " "},
      {"\xE2\x80\x81", " "}, {"\xE2\x80\x82", " "}, {"\xE2\x80\x83", " "}, {"\xE2\x80\x84", " "},
      {"\xE2\x80\x85", " "}, {"\xE2\x80\x86", " "}, {"\xE2\x80\x87", " "}, {"\xE2\x80\x88", " "},
      {"\xE2\x80\x89", " "}, {"\xE2\x80\x8A", " "}, {"\xE2\x80\xAF", " "}, {"\xE2\x81\x9F", " "},
      {"\xE3\x80\x80", " "},
  };
  for (const auto &[from, to] : folds) {
    size_t position = 0;
    while ((position = trimmed.find(from, position)) != std::string::npos) {
      trimmed.replace(position, from.size(), to);
      position += to.size();
    }
  }
  // NFC.
  utf8proc_uint8_t *result = nullptr;
  const auto *input = reinterpret_cast<const utf8proc_uint8_t *>(trimmed.data());
  const utf8proc_ssize_t length =
      utf8proc_map(input, static_cast<utf8proc_ssize_t>(trimmed.size()), &result,
                   static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPOSE));
  if (length < 0) return trimmed;
  std::string out(reinterpret_cast<const char *>(result), static_cast<size_t>(length));
  utf8proc_free(result);
  return out;
}

bool matches(const std::vector<std::string> &lines, const std::vector<std::string> &pattern, size_t offset,
             const std::function<bool(const std::string &, const std::string &)> &compare) {
  if (offset + pattern.size() > lines.size()) return false;
  for (size_t index = 0; index < pattern.size(); index++) {
    if (!compare(lines[offset + index], pattern[index])) return false;
  }
  return true;
}

int64_t seek(const std::vector<std::string> &lines, const std::vector<std::string> &pattern, int64_t start,
             bool eof = false) {
  if (pattern.empty()) return -1;
  const std::vector<std::function<bool(const std::string &, const std::string &)>> comparators = {
      [](const std::string &left, const std::string &right) { return left == right; },
      [](const std::string &left, const std::string &right) { return trimRight(left) == trimRight(right); },
      [](const std::string &left, const std::string &right) { return trim(left) == trim(right); },
      [](const std::string &left, const std::string &right) { return normalize(left) == normalize(right); },
  };
  if (eof) {
    const int64_t offset = static_cast<int64_t>(lines.size()) - static_cast<int64_t>(pattern.size());
    if (offset < start) return -1;
    for (const auto &compare : comparators) {
      if (matches(lines, pattern, static_cast<size_t>(offset), compare)) return offset;
    }
    return -1;
  }
  for (const auto &compare : comparators) {
    for (int64_t offset = start; offset <= static_cast<int64_t>(lines.size()) - static_cast<int64_t>(pattern.size());
         offset++) {
      if (matches(lines, pattern, static_cast<size_t>(offset), compare)) return offset;
    }
  }
  return -1;
}

struct Replacement {
  int64_t start;
  int64_t remove;
  std::vector<std::string> insert;
};

std::vector<Replacement> computeReplacements(const std::vector<std::string> &lines, const std::string &path,
                                             const std::vector<UpdateFileChunk> &chunks) {
  std::vector<Replacement> replacements;
  int64_t lineIndex = 0;
  for (const auto &chunk : chunks) {
    if (chunk.changeContext) {
      const int64_t context = seek(lines, {*chunk.changeContext}, lineIndex);
      if (context == -1) throw std::runtime_error("Failed to find context '" + *chunk.changeContext + "' in " + path);
      lineIndex = context + 1;
    }
    if (chunk.oldLines.empty()) {
      replacements.push_back({static_cast<int64_t>(lines.size()), 0, chunk.newLines});
      continue;
    }
    std::vector<std::string> oldLines = chunk.oldLines;
    std::vector<std::string> newLines = chunk.newLines;
    int64_t found = seek(lines, oldLines, lineIndex, chunk.endOfFile.value_or(false));
    if (found == -1 && !oldLines.empty() && oldLines.back().empty()) {
      oldLines.pop_back();
      if (!newLines.empty() && newLines.back().empty()) newLines.pop_back();
      found = seek(lines, oldLines, lineIndex, chunk.endOfFile.value_or(false));
    }
    if (found == -1 && std::all_of(chunk.oldLines.begin(), chunk.oldLines.end(),
                                  [](const std::string &line) { return line.empty(); })) {
      const std::string expected = chunk.oldLines.size() == 1
                                       ? "an expected blank line"
                                       : std::to_string(chunk.oldLines.size()) + " consecutive blank lines";
      throw std::runtime_error("Failed to find " + expected + " in " + path);
    }
    if (found == -1) {
      throw std::runtime_error("Failed to find expected lines in " + path + ":\n" + joinLines(chunk.oldLines, "\n"));
    }
    replacements.push_back({found, static_cast<int64_t>(oldLines.size()), newLines});
    lineIndex = found + static_cast<int64_t>(oldLines.size());
  }
  std::stable_sort(replacements.begin(), replacements.end(),
                   [](const Replacement &left, const Replacement &right) { return left.start < right.start; });
  return replacements;
}

}  // namespace

std::string BoundaryError::message() const {
  return "The " + boundary + " line of the patch must be '" +
         (boundary == "first" ? "*** Begin Patch" : "*** End Patch") + "'";
}

std::string InvalidHunkError::message() const {
  if (reason) return "Invalid hunk at line " + std::to_string(lineNumber) + ": " + *reason;
  return "Invalid hunk at line " + std::to_string(lineNumber) + ": '" + line +
         "' is not a valid hunk header. Valid hunk headers: '*** Add File: {path}', '*** Delete File: {path}', "
         "'*** Update File: {path}'";
}

std::string message(const ParseError &error) {
  return std::visit([](const auto &value) { return value.message(); }, error);
}

Result<std::vector<Hunk>, ParseError> parse(std::string_view patchText) {
  std::vector<std::string> lines;
  for (std::string line : splitLines(stripHeredoc(trim(patchText)))) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.push_back(std::move(line));
  }
  const int64_t begin = !lines.empty() && trim(lines[0]) == "*** Begin Patch" ? 0 : -1;
  const int64_t end = !lines.empty() && trim(lines.back()) == "*** End Patch" ? static_cast<int64_t>(lines.size()) - 1 : -1;
  if (begin == -1) return Result<std::vector<Hunk>, ParseError>::err(ParseError{BoundaryError{"first"}});
  if (end == -1 || begin >= end) return Result<std::vector<Hunk>, ParseError>::err(ParseError{BoundaryError{"last"}});

  std::vector<Hunk> hunks;
  int64_t index = begin + 1;
  while (index < end) {
    const std::string &line = lines[static_cast<size_t>(index)];
    const std::string header = trim(line);
    if (index == begin + 1 && header.starts_with("*** Environment ID:") &&
        !trim(header.substr(std::string("*** Environment ID:").size())).empty()) {
      index++;
      continue;
    }
    if (header.starts_with("*** Add File: ")) {
      const std::string path = trim(header.substr(std::string("*** Add File: ").size()));
      auto parsed = parseAdd(lines, static_cast<size_t>(index) + 1, static_cast<size_t>(end), path);
      if (auto *error = std::get_if<InvalidHunkError>(&parsed)) {
        return Result<std::vector<Hunk>, ParseError>::err(ParseError{*error});
      }
      auto &add = std::get<ParsedAdd>(parsed);
      hunks.push_back(AddHunk{path, add.content});
      index = static_cast<int64_t>(add.next);
      continue;
    }
    if (header.starts_with("*** Delete File: ")) {
      const std::string path = trim(header.substr(std::string("*** Delete File: ").size()));
      std::optional<std::string> next;
      if (index + 1 < static_cast<int64_t>(lines.size())) next = trim(lines[static_cast<size_t>(index) + 1]);
      if (index + 1 < end && next && !isBoundary(*next)) {
        if (next->starts_with("*** ")) {
          return Result<std::vector<Hunk>, ParseError>::err(
              ParseError{InvalidHunkError{*next, index + 2, std::nullopt}});
        }
        return Result<std::vector<Hunk>, ParseError>::err(ParseError{InvalidHunkError{
            *next, index + 2,
            "Unexpected line after Delete File '" + path + "': '" + *next + "'. Delete hunks do not contain body lines"}});
      }
      hunks.push_back(DeleteHunk{path});
      index++;
      continue;
    }
    if (header.starts_with("*** Update File: ")) {
      const std::string path = trim(header.substr(std::string("*** Update File: ").size()));
      int64_t next = index + 1;
      while (next < static_cast<int64_t>(lines.size()) && trimRight(lines[static_cast<size_t>(next)]) == "*** End of File")
        next++;
      std::optional<std::string> movePath;
      if (next < static_cast<int64_t>(lines.size())) {
        const std::string move = trimRight(lines[static_cast<size_t>(next)]);
        if (move == "*** Move to:" || move.starts_with("*** Move to: ")) {
          static constexpr std::string_view prefix = "*** Move to: ";
          // JavaScript's slice returns empty when the prefix is just the label.
          movePath = trim(move.size() > prefix.size() ? std::string_view(move).substr(prefix.size()) : std::string_view{});
          if (movePath->empty()) {
            return Result<std::vector<Hunk>, ParseError>::err(ParseError{
                InvalidHunkError{trim(lines[static_cast<size_t>(next)]), next + 1,
                                 "Move destination for '" + path + "' must not be empty"}});
          }
          next++;
        }
      }
      auto parsed = parseUpdate(lines, static_cast<size_t>(next), static_cast<size_t>(end), path,
                                static_cast<size_t>(index));
      if (auto *error = std::get_if<InvalidHunkError>(&parsed)) {
        return Result<std::vector<Hunk>, ParseError>::err(ParseError{*error});
      }
      auto &update = std::get<ParsedUpdate>(parsed);
      hunks.push_back(UpdateHunk{path, movePath, update.chunks});
      index = static_cast<int64_t>(update.next);
      continue;
    }
    return Result<std::vector<Hunk>, ParseError>::err(ParseError{InvalidHunkError{header, index + 1, std::nullopt}});
  }
  return Result<std::vector<Hunk>, ParseError>::ok(std::move(hunks));
}

FileUpdate derive(const std::string &path, const std::vector<UpdateFileChunk> &chunks, const std::string &original) {
  const bom::Split source = bom::split(original);
  std::vector<std::string> lines = splitLines(source.text);
  if (!lines.empty() && lines.back().empty()) lines.pop_back();
  std::vector<Replacement> replacements = computeReplacements(lines, path, chunks);
  for (auto it = replacements.rbegin(); it != replacements.rend(); ++it) {
    const auto start = lines.begin() + it->start;
    const auto remove = std::min<size_t>(static_cast<size_t>(it->remove), static_cast<size_t>(lines.end() - start));
    lines.erase(start, start + static_cast<std::ptrdiff_t>(remove));
    lines.insert(lines.begin() + it->start, it->insert.begin(), it->insert.end());
  }
  // The split removed the file's terminating newline, so restore exactly one
  // and keep any trailing blank line.
  lines.push_back("");
  const bom::Split next = bom::split(joinLines(lines, "\n"));
  return {next.text, source.bom || next.bom};
}

std::string joinBom(std::string_view text, bool bom) { return bom::join(text, bom); }

}  // namespace lazycode::util::patch
