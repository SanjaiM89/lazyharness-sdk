#include "schema/config_instruction_plugin.hpp"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <set>
#include <system_error>
#include <utility>

#include "util/glob.hpp"
#include "util/media.hpp"
#include "util/url.hpp"

namespace lazycode::schema::config_instruction_plugin {

namespace {

const util::media::PathFlavor &flavor() {
  static const util::media::PathFlavor value(false);
  return value;
}

std::string dirname(const std::string &path) {
  if (path.empty()) return ".";
  const bool hasRoot = path.front() == '/';
  std::ptrdiff_t end = -1;
  bool matchedSlash = true;
  for (std::ptrdiff_t index = static_cast<std::ptrdiff_t>(path.size()) - 1; index >= 1; --index) {
    if (path[static_cast<size_t>(index)] == '/') {
      if (!matchedSlash) {
        end = index;
        break;
      }
    } else {
      matchedSlash = false;
    }
  }
  if (end == -1) return hasRoot ? "/" : ".";
  if (hasRoot && end == 1) return "//";
  return path.substr(0, static_cast<size_t>(end));
}

std::string errorTagFromErrno(int code) {
  if (code == ENOENT || code == ENOTDIR) return "NotFound";
  if (code == EACCES || code == EPERM) return "PermissionDenied";
  return "Unknown";
}

HostFileStat defaultStat(const std::string &filepath) {
  const util::fs_util::Service fs;
  HostFileStat out;
  out.type = fs.stat(filepath);
  if (out.type != util::fs_util::DirectoryEntry::Type::File) return out;
  std::error_code error;
  const auto size = std::filesystem::file_size(filepath, error);
  if (error) {
    if (error == std::errc::no_such_file_or_directory) {
      throw util::fs_util::PlatformError("NotFound", "ENOENT", "stat", filepath);
    }
    if (error == std::errc::permission_denied) {
      throw util::fs_util::PlatformError("PermissionDenied", "EACCES", "stat", filepath);
    }
    throw util::fs_util::PlatformError("Unknown", error.message(), "stat", filepath);
  }
  out.size = static_cast<uint64_t>(size);
  return out;
}

std::vector<unsigned char> defaultRead(const std::string &filepath, uint64_t maxBytes) {
  std::ifstream input(filepath, std::ios::binary);
  if (!input) {
    const int code = errno;
    throw util::fs_util::PlatformError(errorTagFromErrno(code), code == 0 ? "EIO" : std::to_string(code), "read",
                                       filepath);
  }
  std::vector<unsigned char> out;
  const uint64_t limit = maxBytes;
  std::vector<char> buffer(8192);
  while (out.size() < limit) {
    const size_t wanted = static_cast<size_t>(std::min<uint64_t>(buffer.size(), limit - out.size()));
    input.read(buffer.data(), static_cast<std::streamsize>(wanted));
    const std::streamsize got = input.gcount();
    if (got <= 0) break;
    out.insert(out.end(), reinterpret_cast<const unsigned char *>(buffer.data()),
               reinterpret_cast<const unsigned char *>(buffer.data()) + got);
    if (got < static_cast<std::streamsize>(wanted)) break;
  }
  return out;
}

std::vector<std::string> defaultScan(const std::string &pattern, const std::optional<std::string> &cwd) {
  util::glob::Options options;
  options.absolute = true;
  options.include = util::glob::Options::Include::file;
  options.dot = true;
  if (cwd) options.cwd = *cwd;
  return util::fs_util::scan(pattern, options);
}

}  // namespace

bool isUrl(const std::string &source) {
  const auto parsed = util::Url::parse(source);
  return parsed && (parsed->scheme() == "http" || parsed->scheme() == "https");
}

bool isMissingOrDenied(const util::fs_util::PlatformError &error) {
  return error.tag() == "NotFound" || util::fs_util::isAccessDenied(error) || error.code() == "ENOTDIR" ||
         error.code() == "EISDIR";
}

HostFileOutcome readHostFile(const std::string &filepath, const Stat &stat, const ReadBytes &read) {
  HostFileStat info;
  try {
    info = stat ? stat(filepath) : defaultStat(filepath);
  } catch (const util::fs_util::PlatformError &error) {
    if (isMissingOrDenied(error)) return HostFileMissing{};
    return util::instructions::unavailable;
  }
  if (info.type != util::fs_util::DirectoryEntry::Type::File || info.size > MAX_BYTES) return HostFileMissing{};

  std::vector<unsigned char> bytes;
  try {
    bytes = read ? read(filepath, MAX_BYTES + 1) : defaultRead(filepath, MAX_BYTES + 1);
  } catch (const util::fs_util::PlatformError &error) {
    if (isMissingOrDenied(error)) return HostFileMissing{};
    return util::instructions::unavailable;
  }
  if (bytes.size() > MAX_BYTES) return HostFileMissing{};
  return session_cwd_instructions::File{filepath, std::string(bytes.begin(), bytes.end())};
}

std::vector<std::string> match(const std::string &source, const MatchContext &context, const IsDir &isDir,
                               const MatchScan &scan, const MatchGlobUp &globUp) {
  const std::string expanded = source.starts_with("~/") ? flavor().join({context.home, source.substr(2)}) : source;
  const IsDir checkDir = isDir ? isDir : IsDir(util::fs_util::isDir);
  const MatchScan scanPattern = scan ? scan : MatchScan(defaultScan);
  const MatchGlobUp globUpPattern =
      globUp ? globUp : MatchGlobUp([](const std::string &pattern, const std::string &start, const std::string &stop) {
        return util::fs_util::globUp(pattern, start, stop);
      });

  if (flavor().isAbsolute(expanded)) {
    const std::string directory = dirname(expanded);
    const bool hasLiteralParent = checkDir(directory);
    const std::string pattern = hasLiteralParent ? flavor().basename(expanded) : expanded;
    try {
      return scanPattern(pattern, hasLiteralParent ? std::optional<std::string>(directory) : std::nullopt);
    } catch (...) {
      return {};
    }
  }
  if (context.project) return globUpPattern(expanded, context.start, context.root);
  if (!context.discoveryGlobal) return {};
  try {
    return scanPattern(expanded, std::optional<std::string>(context.globalConfig));
  } catch (...) {
    return {};
  }
}

std::vector<std::string> instructionSources(const std::vector<config::Entry> &entries) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (const config::Entry &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document || !document->info.instructions) continue;
    for (const std::string &source : *document->info.instructions) {
      if (seen.insert(source).second) out.push_back(source);
    }
  }
  return out;
}

}  // namespace lazycode::schema::config_instruction_plugin
