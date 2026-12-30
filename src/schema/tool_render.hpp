#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "schema/filesystem.hpp"
#include "schema/tool_output.hpp"

// Concise line-oriented model content for the glob and grep tools.
namespace lazycode::schema::tool_render {

// Raw glob entries formatted as paths, with a note when the search was cut off.
std::string globModelContent(const std::vector<filesystem::Entry> &entries, bool truncated = false);

struct GrepRendered {
  std::string content;
  bool truncated = false;

  bool operator==(const GrepRendered &) const = default;
};

// Whole matches up to the output byte budget, leaving room for the truncation
// notice. A long previewed line notes how many matches it hid.
GrepRendered grepRender(const std::vector<filesystem::Match> &matches, bool truncated = false,
                        std::int64_t maxBytes = tool_output::MAX_BYTES);

std::string grepModelContent(const std::vector<filesystem::Match> &matches, bool truncated = false,
                             std::int64_t maxBytes = tool_output::MAX_BYTES);

}  // namespace lazycode::schema::tool_render
