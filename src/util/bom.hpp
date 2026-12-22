#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::bom {

struct Split {
  bool bom;
  std::string text;
};

struct Sync {
  std::string text;
  std::optional<std::string> bytes;
};

Split split(std::string_view text);
std::string join(std::string_view text, bool bom);
bool has(const std::vector<unsigned char> &content);
Split decodeBytes(const std::vector<unsigned char> &content);
Sync syncBytes(const std::vector<unsigned char> &content, bool bom);

}  // namespace lazycode::util::bom
