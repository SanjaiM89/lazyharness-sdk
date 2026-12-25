#pragma once

#include <string>

#include "schema/file_diff.hpp"

namespace lazycode::schema::tool_file_diff {

// Mirrors `fileDiff` in packages/core/src/tool/plugin/file-diff.ts using the
// jsdiff 8.0.4 line tokenizer, Myers diff, unified patch builder, and patch
// formatter semantics.
file_diff::Info fileDiff(const std::string &file, const std::string &before, const std::string &after,
                         file_diff::Status status = file_diff::Status::modified);

}  // namespace lazycode::schema::tool_file_diff
