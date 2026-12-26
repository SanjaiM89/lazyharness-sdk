#include "schema/config_command_plugin.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

#include <nlohmann/json.hpp>
#include <utf8proc.h>

#include "util/command.hpp"
#include "util/config_markdown.hpp"
#include "util/fs_util.hpp"
#include "util/glob.hpp"
#include "util/media.hpp"

namespace lazycode::schema::config_command_plugin {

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

size_t parsePosition(std::string_view digits) {
  size_t value = 0;
  for (const char ch : digits) {
    const size_t digit = static_cast<size_t>(ch - '0');
    if (value > (std::numeric_limits<size_t>::max() - digit) / 10) {
      return std::numeric_limits<size_t>::max();
    }
    value = value * 10 + digit;
  }
  return value;
}

struct Placeholder {
  size_t end = 0;
  size_t position = 0;
};

// Scans `/\$([1-9]\d*)/g`.
std::optional<Placeholder> placeholderAt(std::string_view text, size_t at) {
  if (at >= text.size() || text[at] != '$' || at + 1 >= text.size()) return std::nullopt;
  const char first = text[at + 1];
  if (first < '1' || first > '9') return std::nullopt;
  size_t end = at + 2;
  while (end < text.size() && text[end] >= '0' && text[end] <= '9') ++end;
  return Placeholder{end, parsePosition(text.substr(at + 1, end - at - 1))};
}

std::string interpolateArguments(const std::string &template_, const std::string &input) {
  const std::vector<std::string> args = util::command::parseArguments(input);
  size_t last = 0;
  for (size_t at = 0; at < template_.size();) {
    if (const auto placeholder = placeholderAt(template_, at)) {
      last = std::max(last, placeholder->position);
      at = placeholder->end;
    } else {
      ++at;
    }
  }

  std::string withArguments;
  withArguments.reserve(template_.size() + input.size());
  for (size_t at = 0; at < template_.size();) {
    if (template_.compare(at, std::string_view("$ARGUMENTS").size(), "$ARGUMENTS") == 0) {
      withArguments += input;
      at += std::string_view("$ARGUMENTS").size();
      continue;
    }
    if (const auto placeholder = placeholderAt(template_, at)) {
      const size_t position = placeholder->position;
      const size_t argIndex = position == 0 ? std::numeric_limits<size_t>::max() : position - 1;
      if (argIndex >= args.size()) {
        // Missing positional arguments expand to nothing.
      } else if (position == last) {
        for (size_t index = argIndex; index < args.size(); ++index) {
          if (index != argIndex) withArguments.push_back(' ');
          withArguments += args[index];
        }
      } else {
        withArguments += args[argIndex];
      }
      at = placeholder->end;
      continue;
    }
    withArguments.push_back(template_[at]);
    ++at;
  }

  if (last == 0 && template_.find("$ARGUMENTS") == std::string::npos && !trimJs(input).empty()) {
    return trimJs(withArguments + "\n\n" + input);
  }
  return trimJs(withArguments);
}

struct ShellMatch {
  size_t start = 0;
  size_t end = 0;
  std::string source;
};

// Scans `/!`([^`]+)`/g`.
std::vector<ShellMatch> shellMatches(std::string_view text) {
  std::vector<ShellMatch> matches;
  for (size_t at = 0; at < text.size();) {
    if (text[at] != '!' || at + 1 >= text.size() || text[at + 1] != '`') {
      ++at;
      continue;
    }
    const size_t close = text.find('`', at + 2);
    if (close == std::string_view::npos || close == at + 2) {
      ++at;
      continue;
    }
    matches.push_back(ShellMatch{at, close + 1, std::string(text.substr(at + 2, close - at - 2))});
    at = close + 1;
  }
  return matches;
}

std::vector<std::string> scanFiles(const std::string &directory, const std::string &pattern) {
  util::glob::Options options;
  options.cwd = directory;
  options.absolute = true;
  options.dot = true;
  options.symlink = true;
  return util::fs_util::scan(pattern, options);
}

}  // namespace

std::optional<MarkdownCommand> decode(const std::string &directory, const std::string &filepath,
                                      std::string_view content) {
  const auto markdown = util::config_markdown::parseOption(content);
  if (!markdown || !markdown->data.is_object()) return std::nullopt;
  config::command::Info info;
  try {
    Json input = util::config_markdown::joinLegacyVariant(markdown->data);
    input["template"] = trimJs(markdown->content);
    info = Codec<config::command::Info>::decode(input);
  } catch (const DecodeFailure &) {
    return std::nullopt;
  }
  const util::media::PathFlavor flavor = util::media::pathFlavor(directory);
  std::string name = flavor.relative(directory, filepath);
  std::replace(name.begin(), name.end(), '\\', '/');
  for (const auto prefix : sourceDirectories) {
    const std::string leading = std::string(prefix) + "/";
    if (name.starts_with(leading)) {
      name.erase(0, leading.size());
      break;
    }
  }
  if (name.ends_with(".md")) name.erase(name.size() - 3);
  return MarkdownCommand{std::move(name), std::move(info)};
}

std::vector<MarkdownCommand> loadDirectory(const std::string &directory, const Scan &scan,
                                           const ReadFile &readFile) {
  std::vector<std::string> files;
  try {
    files = scan ? scan(directory, "{command,commands}/**/*.md") : scanFiles(directory, "{command,commands}/**/*.md");
  } catch (...) {
    return {};
  }
  std::sort(files.begin(), files.end());
  std::vector<MarkdownCommand> out;
  out.reserve(files.size());
  for (const auto &filepath : files) {
    try {
      const std::optional<std::string> content =
          readFile ? readFile(filepath) : util::fs_util::readFileStringSafe(filepath);
      if (!content) continue;
      if (auto command = decode(directory, filepath, *content)) out.push_back(std::move(*command));
    } catch (...) {
      // A single unreadable or malformed command file must not stop the scan.
    }
  }
  return out;
}

Result<std::string, std::string> evaluateTemplate(const std::string &template_, const std::string &input,
                                                  const ShellRunner &shell) {
  const std::string text = interpolateArguments(template_, input);
  const std::vector<ShellMatch> matches = shellMatches(text);
  if (matches.empty()) return Result<std::string, std::string>::ok(text);
  std::string out;
  size_t at = 0;
  for (const auto &match : matches) {
    out.append(text, at, match.start - at);
    if (!shell) {
      return Result<std::string, std::string>::err(
          "Shell interpolation failed for " + Json(match.source).dump() + ": shell runner unavailable");
    }
    Result<std::string, std::string> output = shell(match.source);
    if (!output.hasValue()) {
      return Result<std::string, std::string>::err(
          "Shell interpolation failed for " + Json(match.source).dump() + ": " + output.error());
    }
    out += output.value();
    at = match.end;
  }
  out.append(text, at, text.size() - at);
  return Result<std::string, std::string>::ok(std::move(out));
}

}  // namespace lazycode::schema::config_command_plugin
