#pragma once

#include <map>
#include <optional>
#include <string>

namespace lazycode::util::which {

// Finds an executable on PATH (with the optional `bin` directory appended).
// mirroring the `which` package: non-executable files are skipped. Windows
// PATHEXT handling is not ported (Linux target; see DIVERGENCES.md).
std::optional<std::string> which(const std::string &cmd,
                                 const std::map<std::string, std::string> *env = nullptr,
                                 const std::optional<std::string> &bin = std::nullopt);

}  // namespace lazycode::util::which
