#pragma once

#include <optional>
#include <string>

#include "schema/worktree.hpp"
#include "util/fs_util.hpp"
#include "util/result.hpp"

namespace lazycode::schema::worktree_directory {

struct DirectoryUnavailableError {
  worktree::AbsolutePath directory;

  bool operator==(const DirectoryUnavailableError &) const = default;
};

// Resolves `input` through the filesystem and requires the result to be a
// directory. The error keeps the caller's original input path.
Result<worktree::AbsolutePath, DirectoryUnavailableError> canonical(const util::fs_util::Service &fs,
                                                                    const worktree::AbsolutePath &input);

}  // namespace lazycode::schema::worktree_directory
