#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

#include "schema/codemode_snapshots.hpp"

namespace lazycode::schema::codemode_snapshot_file {

// Marks a file as a Code Mode snapshot, so a foreign file is refused before
// its header is decoded.
inline constexpr std::string_view MAGIC = "OPENCODE_CODEMODE_SNAPSHOT";
inline constexpr uint8_t VERSION = 1;
// The most a snapshot file may hold, header included.
inline constexpr uint64_t MAX_BYTES = 64ull * 1024 * 1024;
inline constexpr std::string_view DIRECTORY = "codemode";

// The file-backed store over `cacheDirectory/codemode`. `now` defaults to the
// system wall clock, in milliseconds.
codemode_snapshots::Interface fileStore(const std::string &cacheDirectory, std::function<int64_t()> now = {});

}  // namespace lazycode::schema::codemode_snapshot_file
