#include "schema/worktree_directory.hpp"

namespace lazycode::schema::worktree_directory {

Result<worktree::AbsolutePath, DirectoryUnavailableError> canonical(const util::fs_util::Service &fs,
                                                                    const worktree::AbsolutePath &input) {
  const worktree::AbsolutePath resolved = fs.resolve(input);
  if (!fs.isDir(resolved)) return Result<worktree::AbsolutePath, DirectoryUnavailableError>::err(
      DirectoryUnavailableError{.directory = input});
  return Result<worktree::AbsolutePath, DirectoryUnavailableError>::ok(resolved);
}

}  // namespace lazycode::schema::worktree_directory
