#include "schema/tool_file_diff.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lazycode::schema::tool_file_diff {
namespace {

constexpr int kContextLines = 4;

std::vector<std::string> tokenize(const std::string &value) {
  std::vector<std::string> linesAndNewlines;
  std::size_t start = 0;
  std::size_t index = 0;
  while (index < value.size()) {
    if (value[index] == '\n' || (value[index] == '\r' && index + 1 < value.size() && value[index + 1] == '\n')) {
      linesAndNewlines.push_back(value.substr(start, index - start));
      const std::size_t width = value[index] == '\r' ? 2 : 1;
      linesAndNewlines.push_back(value.substr(index, width));
      index += width;
      start = index;
      continue;
    }
    ++index;
  }
  linesAndNewlines.push_back(value.substr(start));

  if (!linesAndNewlines.empty() && linesAndNewlines.back().empty()) linesAndNewlines.pop_back();

  std::vector<std::string> lines;
  for (std::size_t i = 0; i < linesAndNewlines.size(); ++i) {
    const std::string &part = linesAndNewlines[i];
    if (i % 2 == 1) {
      lines.back() += part;
    } else {
      lines.push_back(part);
    }
  }
  return lines;
}

std::vector<std::string> nonEmptyTokens(const std::string &value) {
  std::vector<std::string> result;
  for (std::string &token : tokenize(value)) {
    if (!token.empty()) result.push_back(std::move(token));
  }
  return result;
}

struct ComponentNode {
  int count = 0;
  bool added = false;
  bool removed = false;
  int previous = -1;
};

struct Path {
  int oldPos = -1;
  int last = -1;
};

struct DiffPart {
  bool added = false;
  bool removed = false;
  int count = 0;
  std::string value;
};

class LineDiffer {
 public:
  std::vector<DiffPart> diff(const std::string &oldStr, const std::string &newStr) {
    const std::vector<std::string> oldTokens = nonEmptyTokens(oldStr);
    const std::vector<std::string> newTokens = nonEmptyTokens(newStr);
    const int oldLen = static_cast<int>(oldTokens.size());
    const int newLen = static_cast<int>(newTokens.size());

    nodes_.clear();
    int editLength = 1;
    const int maxEditLength = newLen + oldLen;
    std::map<int, Path> bestPath;
    bestPath[0] = Path{-1, -1};

    Path initial = bestPath[0];
    int newPos = extractCommon(initial, newTokens, oldTokens, 0);
    bestPath[0] = initial;
    if (initial.oldPos + 1 >= oldLen && newPos + 1 >= newLen) {
      return buildValues(initial.last, newTokens, oldTokens);
    }

    int minDiagonalToConsider = std::numeric_limits<int>::min() / 2;
    int maxDiagonalToConsider = std::numeric_limits<int>::max() / 2;

    while (editLength <= maxEditLength) {
      int diagonalPath = std::max(minDiagonalToConsider, -editLength);
      while (diagonalPath <= std::min(maxDiagonalToConsider, editLength)) {
        std::optional<Path> removePath;
        auto removeIt = bestPath.find(diagonalPath - 1);
        if (removeIt != bestPath.end()) {
          removePath = removeIt->second;
          bestPath.erase(removeIt);
        }

        std::optional<Path> addPath;
        auto addIt = bestPath.find(diagonalPath + 1);
        if (addIt != bestPath.end()) addPath = addIt->second;

        bool canAdd = false;
        if (addPath) {
          const int addPathNewPos = addPath->oldPos - diagonalPath;
          canAdd = 0 <= addPathNewPos && addPathNewPos < newLen;
        }
        const bool canRemove = removePath && removePath->oldPos + 1 < oldLen;

        if (!canAdd && !canRemove) {
          bestPath.erase(diagonalPath);
          diagonalPath += 2;
          continue;
        }

        Path basePath;
        if (!canRemove || (canAdd && removePath->oldPos < addPath->oldPos)) {
          basePath = addToPath(*addPath, true, false, 0);
        } else {
          basePath = addToPath(*removePath, false, true, 1);
        }

        newPos = extractCommon(basePath, newTokens, oldTokens, diagonalPath);
        if (basePath.oldPos + 1 >= oldLen && newPos + 1 >= newLen) {
          return buildValues(basePath.last, newTokens, oldTokens);
        }

        bestPath[diagonalPath] = basePath;
        if (basePath.oldPos + 1 >= oldLen) {
          maxDiagonalToConsider = std::min(maxDiagonalToConsider, diagonalPath - 1);
        }
        if (newPos + 1 >= newLen) {
          minDiagonalToConsider = std::max(minDiagonalToConsider, diagonalPath + 1);
        }
        diagonalPath += 2;
      }
      ++editLength;
    }

    return {};
  }

 private:
  int appendNode(int count, bool added, bool removed, int previous) {
    nodes_.push_back(ComponentNode{count, added, removed, previous});
    return static_cast<int>(nodes_.size() - 1);
  }

  Path addToPath(const Path &path, bool added, bool removed, int oldPosInc) {
    if (path.last != -1) {
      const ComponentNode last = nodes_[path.last];
      if (last.added == added && last.removed == removed) {
        return Path{path.oldPos + oldPosInc, appendNode(last.count + 1, added, removed, last.previous)};
      }
    }
    return Path{path.oldPos + oldPosInc, appendNode(1, added, removed, path.last)};
  }

  int extractCommon(Path &basePath, const std::vector<std::string> &newTokens,
                    const std::vector<std::string> &oldTokens, int diagonalPath) {
    const int newLen = static_cast<int>(newTokens.size());
    const int oldLen = static_cast<int>(oldTokens.size());
    int oldPos = basePath.oldPos;
    int newPos = oldPos - diagonalPath;
    int commonCount = 0;
    while (newPos + 1 < newLen && oldPos + 1 < oldLen &&
           oldTokens[oldPos + 1] == newTokens[newPos + 1]) {
      ++newPos;
      ++oldPos;
      ++commonCount;
    }
    if (commonCount > 0) {
      basePath.last = appendNode(commonCount, false, false, basePath.last);
    }
    basePath.oldPos = oldPos;
    return newPos;
  }

  std::vector<DiffPart> buildValues(int lastComponent, const std::vector<std::string> &newTokens,
                                    const std::vector<std::string> &oldTokens) const {
    std::vector<int> components;
    for (int current = lastComponent; current != -1; current = nodes_[current].previous) {
      components.push_back(current);
    }
    std::reverse(components.begin(), components.end());

    std::vector<DiffPart> result;
    int newPos = 0;
    int oldPos = 0;
    for (int index : components) {
      const ComponentNode &component = nodes_[index];
      DiffPart part;
      part.added = component.added;
      part.removed = component.removed;
      part.count = component.count;
      if (!component.removed) {
        for (int i = 0; i < component.count; ++i) {
          part.value += newTokens[newPos + i];
        }
        newPos += component.count;
        if (!component.added) oldPos += component.count;
      } else {
        for (int i = 0; i < component.count; ++i) {
          part.value += oldTokens[oldPos + i];
        }
        oldPos += component.count;
      }
      result.push_back(std::move(part));
    }
    return result;
  }

  std::vector<ComponentNode> nodes_;
};

std::vector<std::string> splitLines(const std::string &text) {
  const bool hasTrailingNewline = !text.empty() && text.back() == '\n';
  std::vector<std::string> result;
  std::size_t start = 0;
  while (true) {
    const std::size_t newline = text.find('\n', start);
    if (newline == std::string::npos) {
      result.push_back(text.substr(start) + '\n');
      break;
    }
    result.push_back(text.substr(start, newline - start) + '\n');
    start = newline + 1;
  }
  if (hasTrailingNewline) {
    result.pop_back();
  } else {
    std::string last = std::move(result.back());
    result.pop_back();
    last.pop_back();
    result.push_back(std::move(last));
  }
  return result;
}

std::vector<std::string> contextLines(const std::vector<std::string> &lines, std::size_t start) {
  std::vector<std::string> result;
  for (std::size_t i = start; i < lines.size(); ++i) result.push_back(" " + lines[i]);
  return result;
}

struct Hunk {
  int oldStart = 0;
  int oldLines = 0;
  int newStart = 0;
  int newLines = 0;
  std::vector<std::string> lines;
};

struct StructuredPatch {
  std::string oldFileName;
  std::string newFileName;
  std::vector<Hunk> hunks;
};

struct DiffEntry {
  bool added = false;
  bool removed = false;
  std::vector<std::string> lines;
};

StructuredPatch structuredPatch(const std::string &oldFileName, const std::string &newFileName,
                                const std::string &oldStr, const std::string &newStr) {
  LineDiffer differ;
  std::vector<DiffPart> parts = differ.diff(oldStr, newStr);
  std::vector<DiffEntry> diff;
  diff.reserve(parts.size() + 1);
  for (DiffPart &part : parts) {
    diff.push_back(DiffEntry{part.added, part.removed, splitLines(part.value)});
  }
  diff.push_back(DiffEntry{});

  std::vector<Hunk> hunks;
  int oldRangeStart = 0;
  int newRangeStart = 0;
  std::vector<std::string> curRange;
  int oldLine = 1;
  int newLine = 1;

  for (int i = 0; i < static_cast<int>(diff.size()); ++i) {
    const DiffEntry &current = diff[i];
    const std::vector<std::string> &lines = current.lines;
    if (current.added || current.removed) {
      if (oldRangeStart == 0) {
        oldRangeStart = oldLine;
        newRangeStart = newLine;
        if (i > 0) {
          const std::vector<std::string> &previous = diff[i - 1].lines;
          if (kContextLines > 0) {
            const std::size_t start = previous.size() > static_cast<std::size_t>(kContextLines)
                                          ? previous.size() - static_cast<std::size_t>(kContextLines)
                                          : 0;
            curRange = contextLines(previous, start);
          } else {
            curRange.clear();
          }
          oldRangeStart -= static_cast<int>(curRange.size());
          newRangeStart -= static_cast<int>(curRange.size());
        }
      }
      const char prefix = current.added ? '+' : '-';
      for (const std::string &line : lines) curRange.push_back(std::string(1, prefix) + line);
      if (current.added) {
        newLine += static_cast<int>(lines.size());
      } else {
        oldLine += static_cast<int>(lines.size());
      }
    } else {
      if (oldRangeStart != 0) {
        if (lines.size() <= static_cast<std::size_t>(kContextLines * 2) &&
            i < static_cast<int>(diff.size()) - 2) {
          for (const std::string &line : lines) curRange.push_back(" " + line);
        } else {
          const int contextSize = std::min(static_cast<int>(lines.size()), kContextLines);
          for (int j = 0; j < contextSize; ++j) curRange.push_back(" " + lines[static_cast<std::size_t>(j)]);
          hunks.push_back(Hunk{oldRangeStart, oldLine - oldRangeStart + contextSize, newRangeStart,
                               newLine - newRangeStart + contextSize, curRange});
          oldRangeStart = 0;
          newRangeStart = 0;
          curRange.clear();
        }
      }
      oldLine += static_cast<int>(lines.size());
      newLine += static_cast<int>(lines.size());
    }
  }

  for (Hunk &hunk : hunks) {
    for (std::size_t i = 0; i < hunk.lines.size(); ++i) {
      if (!hunk.lines[i].empty() && hunk.lines[i].back() == '\n') {
        hunk.lines[i].pop_back();
      } else {
        hunk.lines.insert(hunk.lines.begin() + static_cast<std::ptrdiff_t>(i + 1),
                          "\\ No newline at end of file");
        ++i;
      }
    }
  }

  return StructuredPatch{oldFileName, newFileName, std::move(hunks)};
}

std::string formatPatch(const StructuredPatch &patch) {
  std::vector<std::string> lines;
  if (patch.oldFileName == patch.newFileName) lines.push_back("Index: " + patch.oldFileName);
  lines.push_back(std::string(67, '='));
  lines.push_back("--- " + patch.oldFileName);
  lines.push_back("+++ " + patch.newFileName);
  for (const Hunk &original : patch.hunks) {
    Hunk hunk = original;
    if (hunk.oldLines == 0) --hunk.oldStart;
    if (hunk.newLines == 0) --hunk.newStart;
    lines.push_back("@@ -" + std::to_string(hunk.oldStart) + "," + std::to_string(hunk.oldLines) + " +" +
                    std::to_string(hunk.newStart) + "," + std::to_string(hunk.newLines) + " @@");
    for (const std::string &line : hunk.lines) lines.push_back(line);
  }
  std::string result;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (i > 0) result += '\n';
    result += lines[i];
  }
  result += '\n';
  return result;
}

file_diff::Info whole(const std::string &file, const std::string &before, const std::string &after,
                      file_diff::Status status) {
  const std::string header =
      "Index: " + file + "\n" + std::string(67, '=') + "\n--- " + file + "\n+++ " + file + "\n";
  const bool added = before.empty();
  const std::string &text = added ? after : before;
  if (text.empty()) return file_diff::Info{file, header, 0, 0, status, std::nullopt};

  const char sign = added ? '+' : '-';
  const bool ended = text.back() == '\n';
  const std::string body = ended ? text.substr(0, text.size() - 1) : text;
  int64_t count = 1;
  for (std::size_t index = body.find('\n'); index != std::string::npos; index = body.find('\n', index + 1)) {
    ++count;
  }
  const std::string range = added ? "@@ -0,0 +1," + std::to_string(count) + " @@"
                                  : "@@ -1," + std::to_string(count) + " +0,0 @@";
  std::string marked = body;
  for (std::size_t index = marked.find('\n'); index != std::string::npos; index = marked.find('\n', index + 2)) {
    marked.replace(index, 1, std::string(1, '\n') + sign);
  }
  const std::string patch = header + range + "\n" + sign + marked + "\n" +
                            (ended ? "" : "\\ No newline at end of file\n");
  return file_diff::Info{file, patch, added ? count : 0, added ? 0 : count, status, std::nullopt};
}

}  // namespace

file_diff::Info fileDiff(const std::string &file, const std::string &before, const std::string &after,
                         file_diff::Status status) {
  if (before.empty() || after.empty()) return whole(file, before, after, status);

  const StructuredPatch patch = structuredPatch(file, file, before, after);
  int64_t additions = 0;
  int64_t deletions = 0;
  for (const Hunk &hunk : patch.hunks) {
    for (const std::string &line : hunk.lines) {
      if (!line.empty() && line[0] == '+') {
        ++additions;
      } else if (!line.empty() && line[0] == '-') {
        ++deletions;
      }
    }
  }
  return file_diff::Info{file, formatPatch(patch), additions, deletions, status, std::nullopt};
}

}  // namespace lazycode::schema::tool_file_diff
