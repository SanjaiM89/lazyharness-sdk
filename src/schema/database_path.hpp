#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::schema::database_path {

// SQLite stores paths with forward slashes on Windows. On other platforms the
// text is returned unchanged, so callers pass the platform flag explicitly.
std::string storagePath(std::string_view input, bool windows = false);

// A drive path (`C:/...`) or a UNC path (`//...`) as stored in the database.
bool isWindowsStoragePath(std::string_view input);

// A persisted project or session path may move between operating systems
// during migration, so both POSIX and Windows absolute forms are readable.
std::optional<std::string> storedAbsolutePath(std::string_view input, bool windows = false);

// Throws std::runtime_error when `input` is not a stored absolute path.
std::string absolute(std::string_view input, bool windows = false);

// Converts a stored path back to the platform's separators (backslashes on
// Windows for drive and UNC paths).
std::string toPlatform(std::string_view input, bool windows = false);

std::string absoluteToDriver(std::string_view input, bool windows = false);
std::string absoluteFromDriver(std::string_view input, bool windows = false);

// Legacy sessions may persist an empty directory. Keep that existing value
// readable while normalizing and validating every real directory.
std::string directoryToDriver(std::string_view input, bool windows = false);
std::string directoryFromDriver(std::string_view input, bool windows = false);

std::string pathToDriver(std::string_view input, bool windows = false);
std::string pathFromDriver(std::string_view input, bool windows = false);

// JSON array of absolute paths, as the SQLite text column stores them.
std::string absoluteArrayToDriver(const std::vector<std::string> &input, bool windows = false);

// Throws schema::DecodeFailure when the JSON text is malformed or is not an
// array of strings.
std::vector<std::string> absoluteArrayFromDriver(std::string_view input, bool windows = false);

}  // namespace lazycode::schema::database_path
