#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/filesystem.hpp"
#include "util/media.hpp"
#include "util/result.hpp"

namespace lazycode::schema::ripgrep {

inline constexpr std::size_t ERROR_BYTES = 8 * 1024;
inline constexpr std::size_t MAX_SUBMATCHES = 100;
inline constexpr std::size_t MAX_LINE_CHARS = 2000;

// rg reports data that is not valid UTF-8 as base64 `bytes` instead of `text`.
struct RawData {
  bool bytes = false;
  std::string value;

  bool operator==(const RawData &) const = default;
};

struct RawSubmatch {
  RawData match;
  int64_t start = 0;
  int64_t end = 0;

  bool operator==(const RawSubmatch &) const = default;
};

struct RawMatch {
  RawData path;
  RawData lines;
  int64_t line_number = 0;
  int64_t absolute_offset = 0;
  std::vector<RawSubmatch> submatches;

  bool operator==(const RawMatch &) const = default;
};

struct Error {
  std::string message;
  std::optional<std::string> cause;

  bool operator==(const Error &) const = default;
};

struct InvalidGlobError {
  std::string message;

  bool operator==(const InvalidGlobError &) const = default;
};

struct InvalidPatternError {
  std::string pattern;
  std::string message;

  bool operator==(const InvalidPatternError &) const = default;
};

using RunFailure = std::variant<InvalidGlobError, InvalidPatternError, Error>;

std::string rawText(const RawData &data);

// A long line shows the part around its first match, not its start, which may
// be far from the match. `match` is the byte offset reported by rg.
std::string preview(const RawData &data, int64_t match = 0);

std::string normalizePath(std::string_view value, const util::media::PathFlavor &path);

// Ripgrep also rejects patterns that parse but cannot be built: a literal
// newline outside multiline mode, or a regex that compiles past its size limit.
bool isInvalidPattern(std::string_view stderr);

// Classifies the exit code and captured stderr once the result was not
// truncated. Success and empty results have no failure.
std::optional<RunFailure> classifyFailure(int code, std::string_view stderr,
                                          std::optional<std::string_view> pattern = std::nullopt);

// Decodes one JSON record from `rg --json`; rows that are not matches yield
// no match.
Result<std::optional<filesystem::Match>, Error> parseGrepLine(std::string_view line,
                                                              const util::media::PathFlavor &path);

struct GlobArgsInput {
  std::string pattern;
  bool hidden = false;
  bool follow = false;
};

std::vector<std::string> globArgs(const GlobArgsInput &input);

struct FindArgsInput {
  std::string pattern;
  std::vector<std::string> exclude;
  bool hidden = false;
  bool follow = false;
};

std::vector<std::string> findArgs(const FindArgsInput &input);

struct GrepArgsInput {
  std::string pattern;
  std::optional<std::string> file;
  std::optional<std::string> include;
  bool literal = false;
  bool caseSensitive = true;
};

std::vector<std::string> grepArgs(const GrepArgsInput &input);

// Throws std::runtime_error when the downloaded bytes do not match the pinned
// SHA-256.
void verifyDownload(const std::vector<std::uint8_t> &bytes, std::string_view filename,
                    std::string_view expected);

}  // namespace lazycode::schema::ripgrep
