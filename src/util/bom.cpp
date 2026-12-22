#include "util/bom.hpp"

#include "util/js_text.hpp"

namespace lazycode::util::bom {
namespace {

constexpr std::string_view bomValue = "\xEF\xBB\xBF";

std::string decode(const std::vector<unsigned char> &content) {
  // TextDecoder("utf-8", { ignoreBOM: true }): invalid sequences become U+FFFD
  // and a leading BOM is kept as U+FEFF.
  const std::string_view raw(reinterpret_cast<const char *>(content.data()), content.size());
  return utf16ToUtf8(utf8ToUtf16(raw));
}

}  // namespace

Split split(std::string_view text) {
  size_t start = 0;
  while (text.substr(start).starts_with(bomValue)) start += bomValue.size();
  return {start != 0, std::string(text.substr(start))};
}

std::string join(std::string_view text, bool bom) {
  const std::string stripped = split(text).text;
  return bom ? std::string(bomValue) + stripped : stripped;
}

bool has(const std::vector<unsigned char> &content) {
  return content.size() >= 3 && content[0] == 0xef && content[1] == 0xbb && content[2] == 0xbf;
}

Split decodeBytes(const std::vector<unsigned char> &content) { return split(decode(content)); }

Sync syncBytes(const std::vector<unsigned char> &content, bool bom) {
  const std::string decoded = decode(content);
  const Split current = split(decoded);
  const std::string canonical = bom ? std::string(bomValue) + current.text : current.text;
  return {current.text, decoded == canonical ? std::nullopt : std::optional<std::string>(canonical)};
}

}  // namespace lazycode::util::bom
