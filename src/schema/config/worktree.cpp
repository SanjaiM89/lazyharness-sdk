#include "schema/config/worktree.hpp"

#include <cctype>

namespace {

std::string trimAscii(std::string_view text) {
  size_t start = 0;
  size_t end = text.size();
  const auto space = [](char letter) { return std::isspace(static_cast<unsigned char>(letter)) != 0; };
  while (start < end && space(text[start])) start++;
  while (end > start && space(text[end - 1])) end--;
  return std::string(text.substr(start, end - start));
}

}  // namespace

namespace lazycode::schema {
namespace cfg_worktree = config::worktree;

cfg_worktree::Info Codec<cfg_worktree::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_worktree::Info out;
  out.directory = trimAscii(fields.required<std::string>("directory"));
  if (out.directory.empty()) fields.fail("directory", "expected a non-empty directory");
  return out;
}

Json Codec<cfg_worktree::Info>::encode(const cfg_worktree::Info &value) {
  return Json{{"directory", value.directory}};
}

}  // namespace lazycode::schema
