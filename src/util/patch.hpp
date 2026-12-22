#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "util/result.hpp"

namespace lazycode::util::patch {

struct BoundaryError {
  std::string boundary;  // "first" or "last"
  std::string message() const;
};

struct InvalidHunkError {
  std::string line;
  int64_t lineNumber = 0;
  std::optional<std::string> reason;
  std::string message() const;
};

using ParseError = std::variant<BoundaryError, InvalidHunkError>;
std::string message(const ParseError &error);

struct UpdateFileChunk {
  std::vector<std::string> oldLines;
  std::vector<std::string> newLines;
  std::optional<std::string> changeContext;
  std::optional<bool> endOfFile;
};

struct AddHunk {
  std::string path;
  std::string contents;
};

struct DeleteHunk {
  std::string path;
};

struct UpdateHunk {
  std::string path;
  std::optional<std::string> movePath;
  std::vector<UpdateFileChunk> chunks;
};

using Hunk = std::variant<AddHunk, DeleteHunk, UpdateHunk>;

struct FileUpdate {
  std::string content;
  bool bom;
};

Result<std::vector<Hunk>, ParseError> parse(std::string_view patchText);

// Applies update chunks to an original file, preserving its BOM.
FileUpdate derive(const std::string &path, const std::vector<UpdateFileChunk> &chunks, const std::string &original);

std::string joinBom(std::string_view text, bool bom);

}  // namespace lazycode::util::patch
