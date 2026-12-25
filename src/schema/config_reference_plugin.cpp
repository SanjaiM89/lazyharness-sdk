#include "schema/config_reference_plugin.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <utf8proc.h>

#include "util/media.hpp"

namespace lazycode::schema::config_reference_plugin {

namespace {

bool isJsWhitespace(char32_t code) {
  if (code == 0x09 || code == 0x0a || code == 0x0b || code == 0x0c || code == 0x0d || code == 0x20 ||
      code == 0xa0 || code == 0x1680 || code == 0x2028 || code == 0x2029 || code == 0x202f || code == 0x205f ||
      code == 0x3000 || code == 0xfeff) {
    return true;
  }
  return code >= 0x2000 && code <= 0x200a;
}

// Mirrors path.posix.dirname for the absolute paths config documents use.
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

bool startsLocal(const std::string &value) {
  return !value.empty() && (value.front() == '.' || value.front() == '/' || value.front() == '~');
}

const config::reference::Local *asLocal(const config::reference::Entry &entry) {
  return std::get_if<config::reference::Local>(&entry);
}

const std::string *asString(const config::reference::Entry &entry) {
  return std::get_if<std::string>(&entry);
}

std::string localPath(const util::media::PathFlavor &flavor, const std::string &directory, const std::string &home,
                      const std::string &value) {
  if (value.starts_with("~/")) return flavor.join({home, value.substr(2)});
  if (flavor.isAbsolute(value)) return value;
  return flavor.resolve(directory, value);
}

}  // namespace

bool validAlias(std::string_view name) {
  if (name.empty()) return false;
  size_t index = 0;
  while (index < name.size()) {
    const unsigned char byte = static_cast<unsigned char>(name[index]);
    if (byte == '/' || byte == '`' || byte == ',') return false;
    if (byte < 0x80) {
      if (isJsWhitespace(static_cast<char32_t>(byte))) return false;
      ++index;
      continue;
    }
    utf8proc_int32_t decoded = 0;
    const auto *bytes = reinterpret_cast<const utf8proc_uint8_t *>(name.data() + index);
    const utf8proc_ssize_t length =
        utf8proc_iterate(bytes, static_cast<utf8proc_ssize_t>(name.size() - index), &decoded);
    if (length <= 0) {
      ++index;
      continue;
    }
    if (isJsWhitespace(static_cast<char32_t>(decoded))) return false;
    index += static_cast<size_t>(length);
  }
  return true;
}

std::vector<std::pair<std::string, reference::Source>> resolve(const std::vector<config::Entry> &entries,
                                                              const std::string &directory,
                                                              const std::string &home) {
  const util::media::PathFlavor flavor(false);
  std::vector<std::pair<std::string, reference::Source>> out;

  const auto put = [&](const std::string &name, reference::Source source) {
    const auto found = std::find_if(out.begin(), out.end(), [&](const auto &item) { return item.first == name; });
    if (found == out.end()) {
      out.emplace_back(name, std::move(source));
    } else {
      found->second = std::move(source);
    }
  };

  for (const config::Entry &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document || !document->info.references) continue;
    const std::string docDirectory = document->path ? dirname(*document->path) : directory;
    for (const auto &[name, item] : *document->info.references) {
      if (!validAlias(name)) continue;

      const bool isLocal = asLocal(item) != nullptr || (asString(item) != nullptr && startsLocal(*asString(item)));
      const std::optional<std::string> description =
          isLocal ? (asLocal(item) ? asLocal(item)->description : std::optional<std::string>())
                  : (std::get_if<config::reference::Git>(&item) ? std::get_if<config::reference::Git>(&item)->description
                                                                : std::optional<std::string>());
      const std::optional<bool> hidden =
          isLocal ? (asLocal(item) ? asLocal(item)->hidden : std::optional<bool>())
                  : (std::get_if<config::reference::Git>(&item) ? std::get_if<config::reference::Git>(&item)->hidden
                                                                : std::optional<bool>());

      if (isLocal) {
        const std::string path =
            asString(item) ? *asString(item) : asLocal(item)->path;
        reference::LocalSource source;
        source.path = localPath(flavor, docDirectory, home, path);
        source.description = description;
        source.hidden = hidden;
        put(name, std::move(source));
      } else if (const auto *git = std::get_if<config::reference::Git>(&item)) {
        reference::GitSource source;
        source.repository = git->repository;
        source.branch = git->branch;
        source.description = description;
        source.hidden = hidden;
        put(name, std::move(source));
      } else {
        reference::GitSource source;
        source.repository = *asString(item);
        source.description = description;
        source.hidden = hidden;
        put(name, std::move(source));
      }
    }
  }
  return out;
}

}  // namespace lazycode::schema::config_reference_plugin
