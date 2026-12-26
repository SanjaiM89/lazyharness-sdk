#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/config.hpp"
#include "schema/instructions.hpp"
#include "schema/session_cwd_instructions.hpp"
#include "util/fs_util.hpp"

namespace lazycode::schema::config_instruction_plugin {

// SessionInstructions.MAX_BYTES: instruction guidance larger than 512 KiB is
// skipped instead of crowding out history.
inline constexpr uint64_t MAX_BYTES = 512 * 1024;

// Whether an instruction source is an HTTP(S) URL.
bool isUrl(const std::string &source);

// Missing files, access denials and non-directory/directory path components
// are treated as absent; every other platform error makes instructions
// unavailable.
bool isMissingOrDenied(const util::fs_util::PlatformError &error);

struct HostFileStat {
  util::fs_util::DirectoryEntry::Type type = util::fs_util::DirectoryEntry::Type::Other;
  uint64_t size = 0;

  bool operator==(const HostFileStat &) const = default;
};

struct HostFileMissing {
  bool operator==(const HostFileMissing &) const = default;
};

// A host file read outcome: missing/skipped, unavailable, or the loaded file.
using HostFileOutcome =
    std::variant<HostFileMissing, util::instructions::Unavailable, session_cwd_instructions::File>;

// Injectable stat/read hooks throw PlatformError on failure. Read receives the
// maximum number of bytes (MAX_BYTES + 1), mirroring the bounded stream read.
using Stat = std::function<HostFileStat(const std::string &filepath)>;
using ReadBytes = std::function<std::vector<unsigned char>(const std::string &filepath, uint64_t maxBytes)>;

// Mirrors ConfigInstructionPlugin.readHostFile for host-local instruction
// files: non-files and oversized files are skipped, missing/denied paths are
// missing, and other platform failures make instructions unavailable.
HostFileOutcome readHostFile(const std::string &filepath, const Stat &stat = {}, const ReadBytes &read = {});

struct MatchContext {
  std::string home;
  bool project = false;
  std::string start;
  std::string root;
  bool discoveryGlobal = true;
  std::string globalConfig;
};

using IsDir = std::function<bool(const std::string &path)>;
using MatchScan = std::function<std::vector<std::string>(const std::string &pattern,
                                                         const std::optional<std::string> &cwd)>;
using MatchGlobUp = std::function<std::vector<std::string>(const std::string &pattern, const std::string &start,
                                                           const std::string &stop)>;

// Resolves a configured instruction pattern: `~/` expands against home;
// absolute patterns scan from their literal parent when it exists, otherwise
// scan the whole source as a glob; relative patterns glob upward from start to
// root when project discovery is on, or scan from globalConfig when global
// discovery is on without project discovery. Scan failures yield no matches.
std::vector<std::string> match(const std::string &source, const MatchContext &context, const IsDir &isDir = {},
                               const MatchScan &scan = {}, const MatchGlobUp &globUp = {});

// Unique configured instruction sources across document entries in first-seen
// order (directory entries and non-documents contribute none).
std::vector<std::string> instructionSources(const std::vector<config::Entry> &entries);

}  // namespace lazycode::schema::config_instruction_plugin
