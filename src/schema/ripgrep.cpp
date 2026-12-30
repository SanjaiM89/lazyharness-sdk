#include "schema/ripgrep.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "util/base64.hpp"
#include "util/hash.hpp"
#include "util/js_text.hpp"
#include "util/text_boundary.hpp"

namespace lazycode::schema::ripgrep {
namespace {

using lazycode::util::utf16ToUtf8;
using lazycode::util::utf8ToUtf16;

std::string decodeUtf8Lossy(std::string_view bytes) { return utf16ToUtf8(utf8ToUtf16(bytes)); }

std::vector<std::uint8_t> decodeBase64(std::string_view value) {
  try {
    return lazycode::util::base64ToBytes(value);
  } catch (const std::invalid_argument &) {
    return {};
  }
}

std::u16string around(const std::u16string &text, int64_t at) {
  const int64_t length = static_cast<int64_t>(text.size());
  const int64_t maxLine = static_cast<int64_t>(MAX_LINE_CHARS);
  const int64_t start = std::max<int64_t>(0, std::min<int64_t>(at - maxLine / 2, length - maxLine));
  const std::u16string rest = lazycode::util::text_boundary::tail(text, length - start);
  std::u16string out;
  if (start > 0) out += u"...";
  out += lazycode::util::text_boundary::head(rest, maxLine);
  if (static_cast<int64_t>(rest.size()) > maxLine) out += u"...";
  return out;
}

// TextEncoder().encodeInto(text, new Uint8Array(match)).read: the UTF-16 code
// units consumed before the destination of `match` bytes fills up.
int64_t encodeIntoRead(const std::u16string &text, int64_t match) {
  if (match <= 0) return 0;
  int64_t written = 0;
  size_t index = 0;
  while (index < text.size()) {
    const char16_t code = text[index];
    int64_t bytes = 1;
    size_t advance = 1;
    if (code >= 0xd800 && code <= 0xdbff && index + 1 < text.size() && text[index + 1] >= 0xdc00 &&
        text[index + 1] <= 0xdfff) {
      bytes = 4;
      advance = 2;
    } else if ((code >= 0xd800 && code <= 0xdbff) || (code >= 0xdc00 && code <= 0xdfff)) {
      bytes = 3;
    } else if (code < 0x80) {
      bytes = 1;
    } else if (code < 0x800) {
      bytes = 2;
    } else {
      bytes = 3;
    }
    if (written + bytes > match) break;
    written += bytes;
    index += advance;
  }
  return static_cast<int64_t>(index);
}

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

std::string trimJs(std::string_view value) {
  std::u16string text = utf8ToUtf16(value);
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && isJsWhitespace(text[begin])) begin++;
  while (end > begin && isJsWhitespace(text[end - 1])) end--;
  return utf16ToUtf8(std::u16string_view(text).substr(begin, end - begin));
}

std::string trimEndJs(std::string_view value) {
  std::u16string text = utf8ToUtf16(value);
  size_t end = text.size();
  while (end > 0 && isJsWhitespace(text[end - 1])) end--;
  return utf16ToUtf8(std::u16string_view(text).substr(0, end));
}

bool isNonNegativeInteger(const nlohmann::json &value) {
  if (value.is_number_unsigned()) return true;
  return value.is_number_integer() && value.get<int64_t>() >= 0;
}

bool isPositiveInteger(const nlohmann::json &value) {
  if (value.is_number_unsigned()) return value.get<uint64_t>() > 0;
  return value.is_number_integer() && value.get<int64_t>() > 0;
}

bool readInteger(const nlohmann::json &value, bool positive, int64_t &out) {
  if (positive) {
    if (!isPositiveInteger(value)) return false;
  } else if (!isNonNegativeInteger(value)) {
    return false;
  }
  if (value.is_number_unsigned()) {
    const uint64_t number = value.get<uint64_t>();
    if (number > static_cast<uint64_t>(INT64_MAX)) return false;
    out = static_cast<int64_t>(number);
    return true;
  }
  out = value.get<int64_t>();
  return true;
}

bool decodeRawData(const nlohmann::json &value, RawData &out) {
  if (!value.is_object()) return false;
  const auto text = value.find("text");
  if (text != value.end() && text->is_string()) {
    out = RawData{false, text->get<std::string>()};
    return true;
  }
  const auto bytes = value.find("bytes");
  if (bytes != value.end() && bytes->is_string()) {
    out = RawData{true, bytes->get<std::string>()};
    return true;
  }
  return false;
}

bool decodeRawMatch(const nlohmann::json &value, RawMatch &out, std::string &error) {
  if (!value.is_object()) {
    error = "expected raw match object";
    return false;
  }
  const auto data = value.find("data");
  if (data == value.end() || !data->is_object()) {
    error = "missing data";
    return false;
  }
  if (!decodeRawData(data->value("path", nlohmann::json()), out.path)) {
    error = "invalid path";
    return false;
  }
  if (!decodeRawData(data->value("lines", nlohmann::json()), out.lines)) {
    error = "invalid lines";
    return false;
  }
  const auto lineNumber = data->find("line_number");
  if (lineNumber == data->end() || !readInteger(*lineNumber, true, out.line_number)) {
    error = "invalid line_number";
    return false;
  }
  const auto offset = data->find("absolute_offset");
  if (offset == data->end() || !readInteger(*offset, false, out.absolute_offset)) {
    error = "invalid absolute_offset";
    return false;
  }
  const auto submatches = data->find("submatches");
  if (submatches == data->end() || !submatches->is_array()) {
    error = "invalid submatches";
    return false;
  }
  out.submatches.clear();
  for (const auto &entry : *submatches) {
    if (!entry.is_object()) {
      error = "invalid submatch";
      return false;
    }
    RawSubmatch submatch;
    if (!decodeRawData(entry.value("match", nlohmann::json()), submatch.match)) {
      error = "invalid submatch match";
      return false;
    }
    const auto start = entry.find("start");
    if (start == entry.end() || !readInteger(*start, false, submatch.start)) {
      error = "invalid submatch start";
      return false;
    }
    const auto end = entry.find("end");
    if (end == entry.end() || !readInteger(*end, false, submatch.end)) {
      error = "invalid submatch end";
      return false;
    }
    out.submatches.push_back(std::move(submatch));
  }
  return true;
}

}  // namespace

std::string rawText(const RawData &data) {
  if (!data.bytes) return data.value;
  const auto bytes = decodeBase64(data.value);
  return decodeUtf8Lossy(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
}

std::string preview(const RawData &data, int64_t match) {
  if (!data.bytes) {
    const std::u16string text = utf8ToUtf16(data.value);
    if (static_cast<int64_t>(text.size()) <= static_cast<int64_t>(MAX_LINE_CHARS)) return data.value;
    const bool ascii = data.value.size() == text.size();
    const int64_t at = ascii ? match : encodeIntoRead(text, match);
    return utf16ToUtf8(around(text, at));
  }
  const auto bytes = decodeBase64(data.value);
  const std::string_view raw(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  const std::u16string text = utf8ToUtf16(raw);
  if (static_cast<int64_t>(text.size()) <= static_cast<int64_t>(MAX_LINE_CHARS)) return utf16ToUtf8(text);
  const int64_t end = std::min<int64_t>(std::max<int64_t>(match, 0), static_cast<int64_t>(bytes.size()));
  const std::string_view prefix = raw.substr(0, static_cast<size_t>(end));
  const int64_t at = static_cast<int64_t>(utf8ToUtf16(prefix).size());
  return utf16ToUtf8(around(text, at));
}

std::string normalizePath(std::string_view value, const util::media::PathFlavor &path) {
  std::string out;
  if (path.isWindows()) {
    out.reserve(value.size());
    for (const char c : value) out.push_back(c == '\\' ? '/' : c);
  } else {
    out.assign(value);
  }
  size_t index = 0;
  while (index + 1 < out.size() && out[index] == '.' && out[index + 1] == '/') index += 2;
  out.erase(0, index);
  index = 0;
  while (index < out.size() && out[index] == '/') index++;
  out.erase(0, index);
  return out;
}

bool isInvalidPattern(std::string_view stderr) {
  return stderr.find("regex parse error") != std::string_view::npos ||
         stderr.find("error parsing regex") != std::string_view::npos ||
         stderr.find("is not allowed in a regex") != std::string_view::npos ||
         stderr.find("exceeds size limit") != std::string_view::npos;
}

std::optional<RunFailure> classifyFailure(int code, std::string_view stderr,
                                          std::optional<std::string_view> pattern) {
  if (code == 2) {
    constexpr std::string_view withName = "rg: error parsing glob ";
    constexpr std::string_view withoutName = "error parsing glob ";
    if (stderr.starts_with(withName)) {
      return RunFailure{InvalidGlobError{trimEndJs(stderr.substr(withName.size()))}};
    }
    if (stderr.starts_with(withoutName)) {
      return RunFailure{InvalidGlobError{trimEndJs(stderr.substr(withoutName.size()))}};
    }
    if (pattern && isInvalidPattern(stderr)) {
      return RunFailure{InvalidPatternError{std::string(*pattern), trimJs(stderr)}};
    }
    return std::nullopt;
  }
  if (code != 0 && code != 1) {
    const std::string trimmed = trimJs(stderr);
    return RunFailure{Error{trimmed.empty() ? "ripgrep failed with code " + std::to_string(code) : trimmed,
                            std::nullopt}};
  }
  return std::nullopt;
}

Result<std::optional<filesystem::Match>, Error> parseGrepLine(std::string_view line,
                                                              const util::media::PathFlavor &path) {
  const nlohmann::json parsed = nlohmann::json::parse(line.begin(), line.end(), nullptr, false);
  if (parsed.is_discarded()) {
    return Result<std::optional<filesystem::Match>, Error>::err(
        Error{"Invalid ripgrep JSON output", std::string("invalid JSON")});
  }
  if (!parsed.is_object()) {
    return Result<std::optional<filesystem::Match>, Error>::ok(std::nullopt);
  }
  const auto type = parsed.find("type");
  if (type == parsed.end() || !type->is_string() || type->get<std::string>() != "match") {
    return Result<std::optional<filesystem::Match>, Error>::ok(std::nullopt);
  }
  RawMatch raw;
  std::string detail;
  if (!decodeRawMatch(parsed, raw, detail)) {
    return Result<std::optional<filesystem::Match>, Error>::err(Error{"Invalid ripgrep match output", detail});
  }
  filesystem::Match out;
  out.entry.path = normalizePath(rawText(raw.path), path);
  out.entry.type = filesystem::EntryType::file;
  out.line = raw.line_number;
  out.offset = raw.absolute_offset;
  out.text = preview(raw.lines, raw.submatches.empty() ? 0 : raw.submatches.front().start);
  const size_t count = std::min(raw.submatches.size(), MAX_SUBMATCHES);
  out.submatches.reserve(count);
  for (size_t index = 0; index < count; index++) {
    const auto &submatch = raw.submatches[index];
    out.submatches.push_back(filesystem::Submatch{rawText(submatch.match), submatch.start, submatch.end});
  }
  return Result<std::optional<filesystem::Match>, Error>::ok(std::move(out));
}

std::vector<std::string> globArgs(const GlobArgsInput &input) {
  std::vector<std::string> args{"--no-config", "--files"};
  if (input.hidden) args.push_back("--hidden");
  if (input.follow) args.push_back("--follow");
  args.push_back("--glob=" + input.pattern);
  // Positive globs override rg's hidden-file filter; exclude before applying the result limit.
  if (!input.hidden) args.push_back("--glob=!**/.*");
  args.push_back("--glob=!**/.git/**");
  args.push_back(".");
  return args;
}

std::vector<std::string> findArgs(const FindArgsInput &input) {
  std::vector<std::string> args{"--no-config", "--files"};
  if (input.hidden) args.push_back("--hidden");
  if (input.follow) args.push_back("--follow");
  if (input.pattern != "*") args.push_back("--glob=" + input.pattern);
  for (const auto &pattern : input.exclude) args.push_back("--glob=!" + pattern);
  args.push_back("--glob=!**/.git/**");
  args.push_back(".");
  return args;
}

std::vector<std::string> grepArgs(const GrepArgsInput &input) {
  std::vector<std::string> args{"--no-config", "--json", "--hidden", "--no-messages"};
  if (input.literal) args.push_back("--fixed-strings");
  if (!input.caseSensitive) args.push_back("--ignore-case");
  if (input.include) args.push_back("--glob=" + *input.include);
  args.push_back("--glob=!**/.git/**");
  args.push_back("--");
  args.push_back(input.pattern);
  args.push_back(input.file.value_or("."));
  return args;
}

void verifyDownload(const std::vector<std::uint8_t> &bytes, std::string_view filename,
                    std::string_view expected) {
  const std::string actual =
      util::hash::sha256(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
  if (actual != expected) {
    throw std::runtime_error("ripgrep download " + std::string(filename) +
                             " failed SHA-256 verification: expected " + std::string(expected) + ", got " + actual);
  }
}

}  // namespace lazycode::schema::ripgrep
