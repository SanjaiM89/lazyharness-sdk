#include "schema/skill_core.hpp"

#include <algorithm>
#include <cctype>
#include <limits>

#include <utf8proc.h>

#include "schema/skill_discovery.hpp"
#include "util/fs_util.hpp"
#include "util/media.hpp"

namespace lazycode::schema::skill_core {

namespace {

bool isJsWhitespace(char32_t code) {
  if (code == 0x09 || code == 0x0a || code == 0x0b || code == 0x0c || code == 0x0d || code == 0x20 ||
      code == 0xa0 || code == 0x1680 || code == 0x2028 || code == 0x2029 || code == 0x202f || code == 0x205f ||
      code == 0x3000 || code == 0xfeff) {
    return true;
  }
  return code >= 0x2000 && code <= 0x200a;
}

std::string trimJs(std::string_view value) {
  size_t start = 0;
  while (start < value.size()) {
    utf8proc_int32_t decoded = 0;
    const auto *bytes = reinterpret_cast<const utf8proc_uint8_t *>(value.data() + start);
    const utf8proc_ssize_t length =
        utf8proc_iterate(bytes, static_cast<utf8proc_ssize_t>(value.size() - start), &decoded);
    if (length <= 0) break;
    if (!isJsWhitespace(static_cast<char32_t>(decoded))) break;
    start += static_cast<size_t>(length);
  }
  size_t end = start;
  size_t index = start;
  while (index < value.size()) {
    utf8proc_int32_t decoded = 0;
    const auto *bytes = reinterpret_cast<const utf8proc_uint8_t *>(value.data() + index);
    const utf8proc_ssize_t length =
        utf8proc_iterate(bytes, static_cast<utf8proc_ssize_t>(value.size() - index), &decoded);
    if (length <= 0) {
      index += 1;
      end = index;
      continue;
    }
    const size_t next = index + static_cast<size_t>(length);
    if (!isJsWhitespace(static_cast<char32_t>(decoded))) end = next;
    index = next;
  }
  return std::string(value.substr(start, end - start));
}

std::string posixDirname(const std::string &path) {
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

std::string win32Dirname(const std::string &path) {
  if (path.empty()) return ".";
  const bool drive = path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) != 0 && path[1] == ':';
  size_t end = path.size();
  while (end > 0 && (path[end - 1] == '/' || path[end - 1] == '\\')) --end;
  if (end == 0) {
    const bool slash = path.front() == '/' || path.front() == '\\';
    if (path.size() >= 2 && (path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/')) {
      return std::string(1, path[0]);
    }
    return slash ? std::string(1, path[0]) : ".";
  }
  const size_t rootLength = drive ? ((path.size() >= 3 && (path[2] == '/' || path[2] == '\\')) ? 3 : 2)
                                  : ((path.front() == '/' || path.front() == '\\') ? 1 : 0);
  if (end <= rootLength) {
    if (drive) return path.substr(0, rootLength);
    return rootLength > 0 ? path.substr(0, rootLength) : ".";
  }
  size_t slash = end;
  while (slash > rootLength && path[slash - 1] != '/' && path[slash - 1] != '\\') --slash;
  if (slash == rootLength) {
    if (rootLength > 0) return path.substr(0, rootLength);
    return ".";
  }
  if (drive && slash <= 3) return path.substr(0, rootLength);
  return path.substr(0, slash - 1);
}

std::string dirname(const std::string &path) {
  return util::media::pathFlavor(path).isWindows() ? win32Dirname(path) : posixDirname(path);
}

std::string basename(const std::string &path) {
  return util::media::pathFlavor(path).basename(path);
}

std::vector<std::string> scanFiles(const std::string &directory, const std::string &pattern) {
  util::glob::Options options;
  options.cwd = directory;
  options.absolute = true;
  options.include = util::glob::Options::Include::file;
  options.dot = true;
  options.ignore = util::fs_util::ignoreGlobs();
  return util::fs_util::scan(pattern, options);
}

}  // namespace

std::string uri(const skill::ID &id) { return "skill://" + id; }

std::string uri(const skill::ID &id, std::string_view file) {
  if (file.empty()) return uri(id);
  return "skill://" + id + "/" + std::string(file);
}

bool isUri(std::string_view value) { return value.starts_with("skill://"); }

Location locate(const skill::Info &skill) {
  if (isUri(skill.path)) return VirtualLocation{};
  return DiskLocation{dirname(skill.path)};
}

std::optional<FilePath> parseFilePath(std::string_view value) {
  if (!skill_discovery::isSafeRelativePath(value)) return std::nullopt;
  return std::string(value);
}

std::optional<Address> parseAddress(std::string_view value) {
  if (!isUri(value)) return std::nullopt;
  std::string trimmed(value.substr(std::string_view("skill://").size()));
  while (!trimmed.empty() && trimmed.back() == '/') trimmed.pop_back();
  const size_t slash = trimmed.find('/');
  const std::string id = slash == std::string::npos ? trimmed : trimmed.substr(0, slash);
  if (!skill_discovery::isSafeSegment(id)) return std::nullopt;
  if (slash == std::string::npos) return Address{id, std::nullopt, uri(id)};
  const auto file = parseFilePath(std::string_view(trimmed).substr(slash + 1));
  if (!file) return std::nullopt;
  return Address{id, file, uri(id, *file)};
}

std::string toModelOutput(const skill::Info &skill, const std::vector<std::string> &files) {
  const Location location = locate(skill);
  const std::string directory = std::holds_alternative<VirtualLocation>(location)
                                    ? uri(skill.id)
                                    : std::get<DiskLocation>(location).directory;
  std::string out;
  out += "<skill_content name=\"" + skill.name + "\">\n";
  out += "# Skill: " + skill.name + "\n\n";
  out += trimJs(skill.content) + "\n\n";
  out += "Base directory for this skill: " + directory + "\n";
  out += "Relative paths in this skill (e.g., scripts/, reference/) are relative to this base directory.\n";
  out += "Note: file list is sampled.\n\n";
  out += "<skill_files>\n";
  for (const auto &file : files) out += "<file>" + file + "</file>\n";
  out += "</skill_files>\n";
  out += "</skill_content>";
  return out;
}

Prepared prepare(const skill::Info &skill, const std::optional<std::vector<FilePath>> &virtualFiles,
                 const Scan &scan) {
  const Location location = locate(skill);
  if (std::holds_alternative<VirtualLocation>(location)) {
    const std::string directory = uri(skill.id);
    std::vector<std::string> files;
    if (virtualFiles) {
      for (const auto &file : *virtualFiles) {
        if (file != manifest) files.push_back(file);
      }
    }
    std::sort(files.begin(), files.end());
    if (files.size() > 10) files.resize(10);
    std::vector<std::string> links;
    links.reserve(files.size());
    for (const auto &file : files) links.push_back(uri(skill.id, file));
    return Prepared{directory, toModelOutput(skill, links)};
  }

  const std::string directory = std::get<DiskLocation>(location).directory;
  std::vector<std::string> files;
  if (basename(skill.path) == "SKILL.md") {
    files = scan ? scan(directory, "**/*") : scanFiles(directory, "**/*");
    std::vector<std::string> filtered;
    filtered.reserve(files.size());
    for (auto &file : files) {
      if (basename(file) != "SKILL.md") filtered.push_back(std::move(file));
    }
    files = std::move(filtered);
    std::sort(files.begin(), files.end());
    if (files.size() > 10) files.resize(10);
  }
  return Prepared{directory, toModelOutput(skill, files)};
}

}  // namespace lazycode::schema::skill_core
