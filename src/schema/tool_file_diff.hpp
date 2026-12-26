#pragma once

#include <string>
#include <vector>

#include "schema/file_diff.hpp"

namespace lazycode::schema::tool_file_diff {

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

// jsdiff `structuredPatch` with a configurable context line count.
StructuredPatch structuredPatch(const std::string &oldFileName, const std::string &newFileName,
                                const std::string &oldStr, const std::string &newStr,
                                int contextLines = 4);
std::string formatPatch(const StructuredPatch &patch);

// Mirrors `fileDiff` in packages/core/src/tool/plugin/file-diff.ts using the
// jsdiff 8.0.4 line tokenizer, Myers diff, unified patch builder, and patch
// formatter semantics.
file_diff::Info fileDiff(const std::string &file, const std::string &before, const std::string &after,
                         file_diff::Status status = file_diff::Status::modified);

}  // namespace lazycode::schema::tool_file_diff
