#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lazycode::schema::vcs_patch {

// Mirrors packages/core/src/vcs/patch.ts.
inline constexpr int64_t PATCH_CONTEXT_LINES = 1'000'000;
inline constexpr int64_t MAX_PATCH_BYTES = 10'000'000;
inline constexpr int64_t MAX_TOTAL_PATCH_BYTES = 10'000'000;

struct Patch {
  std::string text;
  bool truncated = false;

  bool operator==(const Patch &) const = default;
};

struct Count {
  int64_t additions = 0;
  int64_t deletions = 0;

  bool operator==(const Count &) const = default;
};

// Ordered map from file path to concatenated patch text, matching JavaScript
// Map insertion order and `get`/concatenation semantics.
struct FileChunks {
  std::vector<std::pair<std::string, std::string>> entries;

  bool contains(const std::string &file) const;
  std::optional<std::string> get(const std::string &file) const;

  bool operator==(const FileChunks &) const = default;
};

std::string emptyPatch(const std::string &file);
std::string addPatch(const std::string &file, const std::string &content);
std::string deletePatch(const std::string &file, const std::string &content);

// Count changed lines in a unified diff, ignoring `+++`/`---` file headers.
Count countPatch(const std::string &patch);

std::optional<std::string> parseQuotedPath(const std::string &value, std::size_t *end = nullptr);
std::string parsePathToken(const std::string &value);
std::optional<std::string> fileFromDiffPath(const std::optional<std::string> &value);
std::optional<std::string> fileFromGitHeader(const std::string &header);
std::optional<std::string> fileFromPatchChunk(const std::string &chunk);

std::vector<std::string> splitGitPatch(const Patch &patch);

FileChunks chunksByFile(const Patch &patch,
                        const std::function<std::optional<std::string>(int index)> &fallback);

}  // namespace lazycode::schema::vcs_patch
