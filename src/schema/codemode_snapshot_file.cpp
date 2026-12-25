#include "schema/codemode_snapshot_file.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "platform/file_ops.hpp"
#include "util/uuid.hpp"

namespace lazycode::schema::codemode_snapshot_file {

namespace {

namespace fs = std::filesystem;
namespace io = lazycode::platform::file_ops;

constexpr size_t MAGIC_SIZE = MAGIC.size();
constexpr size_t VERSION_OFFSET = MAGIC_SIZE;
constexpr size_t LENGTH_OFFSET = VERSION_OFFSET + 1;
constexpr size_t HEADER_OFFSET = LENGTH_OFFSET + 4;
constexpr int64_t RETENTION_MS = 7ll * 24 * 60 * 60 * 1000;
constexpr int64_t GRACE_MS = 60ll * 60 * 1000;
constexpr std::string_view EXTENSION = ".snapshot";
constexpr std::string_view TEMPORARY = ".tmp";

bool endsWith(std::string_view value, std::string_view suffix) {
  return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

// A run ID becomes a file name, so it must stay one path segment.
bool safeRunID(std::string_view runID) {
  return !runID.empty() && runID != "." && runID != ".." && runID.find('/') == std::string_view::npos &&
         runID.find('\\') == std::string_view::npos && runID.find('\0') == std::string_view::npos;
}

bool validUtf8(const std::vector<uint8_t> &bytes) {
  size_t index = 0;
  while (index < bytes.size()) {
    const uint8_t first = bytes[index];
    if (first < 0x80) {
      ++index;
      continue;
    }
    size_t length = 0;
    uint32_t codepoint = 0;
    if ((first & 0xE0) == 0xC0) {
      length = 2;
      codepoint = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
      length = 3;
      codepoint = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
      length = 4;
      codepoint = first & 0x07;
    } else {
      return false;
    }
    if (index + length > bytes.size()) return false;
    for (size_t offset = 1; offset < length; ++offset) {
      const uint8_t next = bytes[index + offset];
      if ((next & 0xC0) != 0x80) return false;
      codepoint = (codepoint << 6) | (next & 0x3F);
    }
    if (length == 2 && codepoint < 0x80) return false;
    if (length == 3 && codepoint < 0x800) return false;
    if (length == 4 && (codepoint < 0x10000 || codepoint > 0x10FFFF)) return false;
    if (codepoint >= 0xD800 && codepoint <= 0xDFFF) return false;
    index += length;
  }
  return true;
}

std::optional<codemode_snapshots::Saved> parse(const std::vector<uint8_t> &content) {
  if (content.size() < HEADER_OFFSET) return std::nullopt;
  for (size_t index = 0; index < MAGIC_SIZE; ++index) {
    if (content[index] != static_cast<uint8_t>(MAGIC[index])) return std::nullopt;
  }
  if (content[VERSION_OFFSET] != VERSION) return std::nullopt;
  const uint32_t length = static_cast<uint32_t>(content[LENGTH_OFFSET]) |
                          (static_cast<uint32_t>(content[LENGTH_OFFSET + 1]) << 8) |
                          (static_cast<uint32_t>(content[LENGTH_OFFSET + 2]) << 16) |
                          (static_cast<uint32_t>(content[LENGTH_OFFSET + 3]) << 24);
  const uint64_t end = static_cast<uint64_t>(HEADER_OFFSET) + length;
  if (length == 0 || end > content.size()) return std::nullopt;
  const std::vector<uint8_t> headerBytes(content.begin() + static_cast<ptrdiff_t>(HEADER_OFFSET),
                                         content.begin() + static_cast<ptrdiff_t>(end));
  if (!validUtf8(headerBytes)) return std::nullopt;
  const std::string text(headerBytes.begin(), headerBytes.end());
  const Json parsed = Json::parse(text, nullptr, false);
  if (parsed.is_discarded()) return std::nullopt;
  auto header = lazycode::schema::decode<codemode_snapshots::Header>(parsed);
  if (!header) return std::nullopt;
  codemode_snapshots::Saved out;
  out.header = std::move(header.value());
  out.bytes.assign(content.begin() + static_cast<ptrdiff_t>(end), content.end());
  return out;
}

codemode_snapshots::Defect defect(std::string message) {
  return codemode_snapshots::Defect{"Error", std::move(message), std::nullopt};
}

}  // namespace

codemode_snapshots::Interface fileStore(const std::string &cacheDirectory, std::function<int64_t()> now) {
  const std::string directory = (fs::path(cacheDirectory) / DIRECTORY).string();
  std::function<int64_t()> clock = now ? std::move(now) : std::function<int64_t()>(io::nowMillis);

  const auto file = [directory](const std::string &runID) {
    return (fs::path(directory) / (runID + std::string(EXTENSION))).string();
  };

  codemode_snapshots::Interface out;
  out.write = [directory, file](const std::string &runID, const codemode_snapshots::Header &header,
                                const std::vector<uint8_t> &bytes) -> codemode_snapshots::WriteResult {
    using Failure = codemode_snapshots::WriteFailure;
    using Result = codemode_snapshots::WriteResult;
    if (!safeRunID(runID)) {
      return Result::err(Failure(codemode_snapshots::WriteError{runID, defect("Unsafe Code Mode run ID")}));
    }
    const std::string json = lazycode::schema::encode(header).dump();
    const uint64_t size = static_cast<uint64_t>(HEADER_OFFSET) + json.size() + bytes.size();
    if (size > MAX_BYTES) {
      return Result::err(Failure(codemode_snapshots::TooLargeError{static_cast<double>(size),
                                                                   static_cast<double>(MAX_BYTES)}));
    }
    std::vector<uint8_t> content;
    content.reserve(static_cast<size_t>(size));
    for (const char character : MAGIC) content.push_back(static_cast<uint8_t>(character));
    content.push_back(VERSION);
    const uint32_t length = static_cast<uint32_t>(json.size());
    content.push_back(static_cast<uint8_t>(length & 0xFF));
    content.push_back(static_cast<uint8_t>((length >> 8) & 0xFF));
    content.push_back(static_cast<uint8_t>((length >> 16) & 0xFF));
    content.push_back(static_cast<uint8_t>((length >> 24) & 0xFF));
    content.insert(content.end(), json.begin(), json.end());
    content.insert(content.end(), bytes.begin(), bytes.end());

    // The temporary file sits beside its destination so the rename replaces it
    // in one step on the same file system.
    const std::string temporary = (fs::path(directory) / (runID + "." + util::uuid() + std::string(TEMPORARY))).string();
    std::string error;
    if (!io::ensurePrivateDirectory(directory, error)) {
      return Result::err(Failure(codemode_snapshots::WriteError{runID, defect(error)}));
    }
    if (!io::writePrivateExclusive(temporary, content.data(), content.size(), error)) {
      io::removeForce(temporary);
      return Result::err(Failure(codemode_snapshots::WriteError{runID, defect(error)}));
    }
    if (!io::renameReplace(temporary, file(runID), error)) {
      io::removeForce(temporary);
      return Result::err(Failure(codemode_snapshots::WriteError{runID, defect(error)}));
    }
    return Result::ok();
  };

  out.read = [file](const std::string &runID) -> std::optional<codemode_snapshots::Saved> {
    if (!safeRunID(runID)) return std::nullopt;
    const std::string target = file(runID);
    const io::Stat info = io::statPath(target);
    if (!info.exists || !info.regular) return std::nullopt;
    if (info.size > static_cast<int64_t>(MAX_BYTES)) {
      io::removeForce(target);
      return std::nullopt;
    }
    // A read that fails for a temporary reason is not damage, so the file stays
    // for a later attempt.
    const auto content = io::readFile(target);
    if (!content) return std::nullopt;
    // The file may have grown between the stat and the read.
    if (content->size() > MAX_BYTES) {
      io::removeForce(target);
      return std::nullopt;
    }
    auto snapshot = parse(*content);
    if (snapshot && snapshot->header.runID == runID) return snapshot;
    io::removeForce(target);
    return std::nullopt;
  };

  out.remove = [file](const std::string &runID) {
    if (!safeRunID(runID)) return;
    io::removeForce(file(runID));
  };

  // A file whose modified time is unknown is never deleted, since its age can't be told.
  const auto removeIfOlder = [](const std::string &target, int64_t cutoff) {
    const io::Stat info = io::statPath(target);
    if (!info.exists || !info.mtimeMs || *info.mtimeMs >= cutoff) return;
    io::removeForce(target);
  };

  out.sweep = [directory, clock, removeIfOlder](const codemode_snapshots::SweepOptions &options) {
    std::vector<std::string> targets;
    for (const std::string &name : io::listNames(directory)) {
      if (endsWith(name, EXTENSION) || endsWith(name, TEMPORARY)) targets.push_back(name);
    }
    // A keep lookup can be a database query; don't pay for it when there is
    // nothing to remove.
    if (targets.empty()) return;
    const std::set<std::string> keep = options.keep ? options.keep() : std::set<std::string>{};
    const int64_t now = clock();
    const double maxAge = options.maxAge.value_or(static_cast<double>(RETENTION_MS));
    const int64_t cutoff = static_cast<int64_t>(static_cast<double>(now) - maxAge);
    const int64_t graceCutoff = now - GRACE_MS;
    for (const std::string &name : targets) {
      const std::string target = (fs::path(directory) / name).string();
      const bool kept =
          endsWith(name, EXTENSION) && keep.count(name.substr(0, name.size() - EXTENSION.size())) > 0;
      removeIfOlder(target, kept ? cutoff : graceCutoff);
    }
  };

  return out;
}

}  // namespace lazycode::schema::codemode_snapshot_file
