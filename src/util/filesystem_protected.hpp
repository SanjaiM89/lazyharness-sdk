#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::filesystem_protected {

// Whether `directory` resolves to the user's home directory. Paths resolve
// lexically against the current working directory, like node:path.resolve.
bool isHome(const std::string &directory);

// Testable form of isHome with an explicit home and working directory.
bool isHomeIn(const std::string &directory, const std::string &home, const std::string &cwd);

// Directory basenames to skip when scanning the home directory, in the order
// upstream spreads them into search excludes.
std::vector<std::string> names();

// The values names() returns on a given platform ("darwin", "win32", other).
std::vector<std::string> namesForPlatform(std::string_view platform);

}  // namespace lazycode::util::filesystem_protected
