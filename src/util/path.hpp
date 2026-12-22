#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util {

std::string getFilename(std::string_view path);
std::string getDirectory(std::string_view path);
std::string getFilenameTruncated(std::string_view path, int64_t maxLength = 20);
std::string truncateMiddle(std::string_view text, int64_t maxLength = 20);

std::string comparablePath(std::string_view path);
std::string comparablePathKey(std::string_view path);
bool containsDirectory(std::string_view parent, std::string_view child);
bool sameDirectory(std::string_view a, std::string_view b);

struct MachinePath {
  std::string machine;
  std::string path;

  bool operator==(const MachinePath &) const = default;
};

std::optional<MachinePath> parseMachinePath(std::string_view text);
bool isMachinePath(std::string_view text);
std::optional<std::string> machineFileURL(std::string_view server, std::string_view text,
                                         std::string_view action = "read");

std::string encodeFilePath(std::string_view filepath);

bool isLineRangeHash(std::string_view hash);

struct LineRange {
  int64_t start;
  int64_t end;

  bool operator==(const LineRange &) const = default;
};

struct PathLineSuffix {
  std::string path;
  std::optional<LineRange> selection;
};

PathLineSuffix parsePathLineSuffix(std::string_view input);

}  // namespace lazycode::util
