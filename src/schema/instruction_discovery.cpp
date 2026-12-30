#include "schema/instruction_discovery.hpp"

#include <string_view>
#include <utility>

#include "schema/instructions.hpp"
#include "schema/tool_file_diff.hpp"
#include "util/js_text.hpp"

namespace lazycode::schema::instruction_discovery {
namespace {

bool isJsWhitespace(char16_t code) {
  switch (code) {
    case 0x0009:
    case 0x000a:
    case 0x000b:
    case 0x000c:
    case 0x000d:
    case 0x0020:
    case 0x00a0:
    case 0x1680:
    case 0x2028:
    case 0x2029:
    case 0x202f:
    case 0x205f:
    case 0x3000:
    case 0xfeff:
      return true;
    default:
      return code >= 0x2000 && code <= 0x200a;
  }
}

std::string trimEndJs(std::string_view value) {
  const std::u16string text = lazycode::util::utf8ToUtf16(value);
  std::size_t end = text.size();
  while (end > 0 && isJsWhitespace(text[end - 1])) end--;
  return lazycode::util::utf16ToUtf8(std::u16string_view(text).substr(0, end));
}

std::string createPatchBody(const File &after, const std::string &before) {
  const lazycode::schema::tool_file_diff::StructuredPatch patch =
      lazycode::schema::tool_file_diff::structuredPatch(after.path, after.path, before, after.content, 3);
  const std::string formatted = lazycode::schema::tool_file_diff::formatPatch(patch);
  const std::size_t at = formatted.find("@@");
  if (at == std::string::npos) {
    return formatted.empty() ? std::string{} : trimEndJs(formatted.substr(formatted.size() - 1));
  }
  return trimEndJs(std::string_view(formatted).substr(at));
}

std::string renderOne(const File &file) {
  return render(std::vector<File>{file});
}

}  // namespace

std::vector<std::string> filenames(bool claude) {
  if (claude) return {"AGENTS.md", "CLAUDE.md"};
  return {"AGENTS.md"};
}

std::string render(const std::vector<File> &files) {
  std::string out;
  for (std::size_t index = 0; index < files.size(); ++index) {
    if (index != 0) out += "\n\n";
    out += "Instructions from: " + files[index].path + "\n" + files[index].content;
  }
  return out;
}

std::optional<std::string> renderUpdate(const std::vector<File> &previous,
                                        const std::vector<File> &current) {
  const lazycode::util::instructions::DiffByKey<File> changes =
      lazycode::util::instructions::diffByKey(
          previous, current, [](const File &file) { return file.path; },
          [](const File &before, const File &after) { return before.content != after.content; });

  std::vector<std::string> parts;
  for (const File &file : changes.removed) {
    parts.push_back("The instructions from " + file.path + " no longer apply.");
  }
  for (const File &file : changes.added) {
    parts.push_back("New instructions apply from:\n" + renderOne(file));
  }
  for (const auto &[before, after] : changes.changed) {
    const std::string diff = "The instructions from " + after.path +
                             " changed. Here's the diff:\n```diff\n" + createPatchBody(after, before.content) +
                             "\n```";
    const std::string replacement = "The instructions changed:\n" + renderOne(after);
    parts.push_back(lazycode::util::jsLength(diff) < lazycode::util::jsLength(replacement) ? diff
                                                                                          : replacement);
  }
  if (parts.empty()) return std::nullopt;

  std::string out;
  for (std::size_t index = 0; index < parts.size(); ++index) {
    if (index != 0) out += "\n\n";
    out += parts[index];
  }
  return out;
}

}  // namespace lazycode::schema::instruction_discovery
