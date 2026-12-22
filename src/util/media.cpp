#include "util/media.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "util/js_text.hpp"

namespace lazycode::util::media {
namespace {

bool isAsciiLetter(char value) { return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z'); }
bool isAsciiDigit(char value) { return value >= '0' && value <= '9'; }

bool isSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

// Decodes the code point starting at index, advancing it.
char32_t decodeCodePoint(std::string_view text, size_t &index) {
  const auto lead = static_cast<unsigned char>(text[index]);
  if (lead < 0x80) {
    index += 1;
    return lead;
  }
  size_t needed = 0;
  char32_t code = 0;
  if ((lead & 0xe0) == 0xc0) {
    needed = 1;
    code = lead & 0x1f;
  } else if ((lead & 0xf0) == 0xe0) {
    needed = 2;
    code = lead & 0x0f;
  } else if ((lead & 0xf8) == 0xf0) {
    needed = 3;
    code = lead & 0x07;
  } else {
    index += 1;
    return 0xfffd;
  }
  if (index + needed >= text.size()) {
    index += 1;
    return 0xfffd;
  }
  for (size_t offset = 1; offset <= needed; offset++) {
    const auto next = static_cast<unsigned char>(text[index + offset]);
    if ((next & 0xc0) != 0x80) {
      index += 1;
      return 0xfffd;
    }
    code = (code << 6) | (next & 0x3f);
  }
  index += needed + 1;
  return code;
}

char32_t codePointBefore(std::string_view text, size_t position) {
  if (position == 0) return 0;
  size_t start = position - 1;
  while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xc0) == 0x80) start--;
  size_t index = start;
  return decodeCodePoint(text, index);
}

// Approximates Unicode \p{L}\p{N}: letters and digits, including the common
// non-ASCII ranges paths use. Symbols such as emoji are not letters.
bool isLetterOrNumber(char32_t code) {
  if (code < 0x80) return isAsciiLetter(static_cast<char>(code)) || isAsciiDigit(static_cast<char>(code)) || code == '_';
  if (code >= 0x00c0 && code <= 0x02af) return !(code == 0x00d7 || code == 0x00f7);  // Latin/Greek/Cyrillic
  if (code >= 0x0300 && code <= 0x04ff) return true;                                // marks, Greek, Cyrillic
  if (code >= 0x0590 && code <= 0x06ff) return true;                                // Hebrew, Arabic
  if (code >= 0x0900 && code <= 0x0dff) return true;                                // Indic
  if (code >= 0x1e00 && code <= 0x1fff) return true;                                // Latin extended
  if (code >= 0x2e80 && code <= 0x9fff) return true;                                // CJK
  if (code >= 0xac00 && code <= 0xd7af) return true;                                // Hangul
  if (code >= 0xf900 && code <= 0xfaff) return true;
  if (code >= 0x10000 && code <= 0x1faff) return false;  // emoji and symbols
  if (code >= 0x20000) return true;                      // CJK extensions
  return false;
}

char lower(char value) { return static_cast<char>(std::tolower(static_cast<unsigned char>(value))); }

std::string toLower(std::string value) {
  for (char &c : value) c = lower(c);
  return value;
}

std::string trim(std::string_view value) {
  size_t start = 0;
  size_t end = value.size();
  while (start < end && isSpace(value[start])) start++;
  while (end > start && isSpace(value[end - 1])) end--;
  return std::string(value.substr(start, end - start));
}

bool containsSpace(std::string_view value) {
  return std::any_of(value.begin(), value.end(), [](char c) { return isSpace(c); });
}

// --- percent decoding -------------------------------------------------------

std::optional<std::string> decodeURIComponent(std::string_view text) {
  std::string out;
  for (size_t index = 0; index < text.size(); index++) {
    if (text[index] != '%') {
      out.push_back(text[index]);
      continue;
    }
    const auto hex = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      if (c >= 'A' && c <= 'F') return c - 'A' + 10;
      return -1;
    };
    if (index + 2 >= text.size()) return std::nullopt;
    const int high = hex(text[index + 1]);
    const int low = hex(text[index + 2]);
    if (high < 0 || low < 0) return std::nullopt;
    out.push_back(static_cast<char>(high * 16 + low));
    index += 2;
  }
  // A decoded value must be valid UTF-8.
  if (utf16ToUtf8(utf8ToUtf16(out)) != out) return std::nullopt;
  return out;
}

// --- asset tables -----------------------------------------------------------

const std::map<std::string, std::string> &extensions() {
  static const std::map<std::string, std::string> table = {
      {".avif", "image/avif"},        {".bmp", "image/bmp"},
      {".gif", "image/gif"},          {".heic", "image/heic"},
      {".heif", "image/heif"},        {".ico", "image/x-icon"},
      {".jpeg", "image/jpeg"},        {".jpg", "image/jpeg"},
      {".png", "image/png"},          {".svg", "image/svg+xml"},
      {".tif", "image/tiff"},         {".tiff", "image/tiff"},
      {".webp", "image/webp"},        {".avi", "video/x-msvideo"},
      {".m4v", "video/mp4"},          {".mkv", "video/x-matroska"},
      {".mov", "video/quicktime"},    {".mp4", "video/mp4"},
      {".ogv", "video/ogg"},          {".webm", "video/webm"},
      {".aac", "audio/aac"},          {".aif", "audio/aiff"},
      {".aiff", "audio/aiff"},        {".caf", "audio/x-caf"},
      {".flac", "audio/flac"},        {".m4a", "audio/mp4"},
      {".mp3", "audio/mpeg"},         {".oga", "audio/ogg"},
      {".ogg", "audio/ogg"},          {".opus", "audio/ogg"},
      {".wav", "audio/wav"},          {".weba", "audio/webm"},
      {".doc", "application/msword"},
      {".docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
      {".epub", "application/epub+zip"},
      {".key", "application/vnd.apple.keynote"},
      {".numbers", "application/vnd.apple.numbers"},
      {".odp", "application/vnd.oasis.opendocument.presentation"},
      {".ods", "application/vnd.oasis.opendocument.spreadsheet"},
      {".odt", "application/vnd.oasis.opendocument.text"},
      {".pages", "application/vnd.apple.pages"},
      {".pdf", "application/pdf"},
      {".ppt", "application/vnd.ms-powerpoint"},
      {".pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
      {".rtf", "application/rtf"},
      {".xls", "application/vnd.ms-excel"},
      {".xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
      {".zip", "application/zip"},
  };
  return table;
}

const std::set<std::string> &documentMimes() {
  static const std::set<std::string> mimes = [] {
    std::set<std::string> result;
    for (const auto &[extension, mime] : extensions()) {
      (void)extension;
      if (mime.starts_with("application/")) result.insert(mime);
    }
    for (const char *extra : {"application/x-iwork-pages-sffpages", "application/x-iwork-numbers-sffnumbers",
                              "application/x-iwork-keynote-sffkey", "application/x-iwork-keynote-sffkeynote",
                              "application/x-zip-compressed", "text/rtf"}) {
      result.insert(extra);
    }
    return result;
  }();
  return mimes;
}

// ASSET_EXTENSION: a known extension not continued by a letter, number or _.
bool hasAssetExtension(std::string_view line) {
  for (size_t index = 0; index < line.size(); index++) {
    if (line[index] != '.') continue;
    for (const auto &[extension, mime] : extensions()) {
      (void)mime;
      if (index + extension.size() > line.size()) continue;
      bool equal = true;
      for (size_t offset = 0; offset < extension.size() && equal; offset++) {
        equal = lower(line[index + offset]) == extension[offset];
      }
      if (!equal) continue;
      const size_t end = index + extension.size();
      if (end >= line.size()) return true;
      size_t next = end;
      if (!isLetterOrNumber(decodeCodePoint(line, next))) return true;
    }
  }
  return false;
}

bool endsWithSlash(std::string_view value) {
  return !value.empty() && (value.back() == '/' || value.back() == '\\');
}

// --- lines and fenced code --------------------------------------------------

std::vector<std::string> splitLines(std::string_view text) {
  std::vector<std::string> lines;
  size_t start = 0;
  for (size_t index = 0; index <= text.size(); index++) {
    if (index == text.size() || text[index] == '\n') {
      lines.emplace_back(text.substr(start, index - start));
      start = index + 1;
    }
  }
  return lines;
}

// Removes fenced code blocks like FENCED_CODE: an opener line and everything
// through the matching closing line, or to the end when the fence is unclosed.
std::string stripFencedCode(std::string_view text) {
  const std::vector<std::string> lines = splitLines(text);
  std::string out;
  size_t index = 0;
  while (index < lines.size()) {
    const std::string &line = lines[index];
    size_t run = 0;
    while (run < line.size() && line[run] == line[0] && (line[0] == '`' || line[0] == '~')) run++;
    if (run >= 3) {
      const std::string fence = line.substr(0, run);
      size_t closing = lines.size();
      for (size_t next = index + 1; next < lines.size(); next++) {
        if (lines[next].starts_with(fence)) {
          closing = next;
          break;
        }
      }
      if (closing == lines.size()) return out;
      index = closing + 1;
      // The closing line's newline is not part of the fence match, so it stays.
      if (closing + 1 < lines.size()) out += "\n";
      continue;
    }
    out += line;
    if (index + 1 < lines.size()) out += "\n";
    index++;
  }
  return out;
}

// --- mention tokenizer ------------------------------------------------------

struct Token {
  int spanGroup = 0;  // 1-3 quoted spans, 4-5 link targets, 0 word
  std::string content;
  std::string wordContent;
  size_t length = 0;
};

bool boundaryBefore(std::string_view line, size_t position) {
  if (position == 0) return true;
  return !isLetterOrNumber(codePointBefore(line, position));
}

bool boundaryAfter(std::string_view line, size_t position) {
  if (position >= line.size()) return true;
  size_t index = position;
  return !isLetterOrNumber(decodeCodePoint(line, index));
}

bool tryQuoted(std::string_view line, size_t position, char quote, int group, Token &token) {
  if (line[position] != quote || !boundaryBefore(line, position)) return false;
  size_t end = position + 1;
  while (end < line.size() && line[end] != quote && line[end] != '\n') end++;
  if (end >= line.size() || line[end] != quote || end == position + 1) return false;
  if (!boundaryAfter(line, end + 1)) return false;
  token = Token{group, std::string(line.substr(position + 1, end - position - 1)), {}, end + 1 - position};
  return true;
}

bool tryBacktick(std::string_view line, size_t position, Token &token) {
  if (line[position] != '`') return false;
  size_t end = position + 1;
  while (end < line.size() && line[end] != '`' && line[end] != '\n') end++;
  if (end >= line.size() || line[end] != '`' || end == position + 1) return false;
  token = Token{1, std::string(line.substr(position + 1, end - position - 1)), {}, end + 1 - position};
  return true;
}

bool tryLink(std::string_view line, size_t position, Token &token) {
  if (line[position] != '[') return false;
  size_t index = position + 1;
  while (index < line.size() && line[index] != '[' && line[index] != ']' && line[index] != '\n') index++;
  if (index >= line.size() || line[index] != ']' || index + 1 >= line.size() || line[index + 1] != '(') return false;
  index += 2;
  if (index < line.size() && line[index] == '<') {
    const size_t start = index + 1;
    size_t end = start;
    while (end < line.size() && line[end] != '>' && line[end] != '<' && line[end] != '\n') end++;
    if (end >= line.size() || line[end] != '>' || end == start) return false;
    if (end + 1 >= line.size() || line[end + 1] != ')') return false;
    token = Token{4, std::string(line.substr(start, end - start)), {}, end + 2 - position};
    return true;
  }
  const size_t start = index;
  int depth = 0;
  while (index < line.size()) {
    const char c = line[index];
    if (c == '\n') return false;
    if (c == '(') {
      depth++;
    } else if (c == ')') {
      if (depth == 0) break;
      depth--;
    }
    index++;
  }
  if (index >= line.size() || line[index] != ')' || depth != 0) return false;
  token = Token{5, std::string(line.substr(start, index - start)), {}, index + 1 - position};
  return true;
}

bool isWordAtom(char value) {
  return !isSpace(value) && value != '`' && value != '"' && value != '\'' && value != '(' && value != ')' &&
         value != '[' && value != ']' && value != '<' && value != '>';
}

bool tryWord(std::string_view line, size_t position, Token &token) {
  for (const bool leadingParen : {true, false}) {
    if (leadingParen != (line[position] == '(')) continue;
    size_t index = position + (leadingParen ? 1 : 0);
    std::string content;
    bool any = false;
    while (index < line.size()) {
      if (isWordAtom(line[index])) {
        content.push_back(line[index]);
        index++;
        any = true;
        continue;
      }
      if (line[index] == '(') {
        size_t end = index + 1;
        while (end < line.size() && isWordAtom(line[end])) end++;
        if (end > index + 1 && end < line.size() && line[end] == ')') {
          content += line.substr(index, end - index + 1);
          index = end + 1;
          any = true;
          continue;
        }
      }
      break;
    }
    if (!any) continue;
    if (index < line.size() && line[index] == ')') index++;
    token = Token{0, {}, content, index - position};
    return true;
  }
  return false;
}

std::vector<Token> tokenize(std::string_view line) {
  std::vector<Token> tokens;
  size_t position = 0;
  while (position < line.size()) {
    Token token;
    if (tryBacktick(line, position, token) || tryQuoted(line, position, '"', 2, token) ||
        tryQuoted(line, position, '\'', 3, token) || tryLink(line, position, token) ||
        tryWord(line, position, token)) {
      tokens.push_back(token);
      position += token.length;
    } else {
      position++;
    }
  }
  return tokens;
}

// The WORD matches inside a span, in order.
std::vector<std::string> wordTokens(std::string_view text) {
  std::vector<std::string> words;
  size_t position = 0;
  while (position < text.size()) {
    Token token;
    if (tryWord(text, position, token)) {
      words.push_back(token.wordContent);
      position += token.length;
    } else {
      position++;
    }
  }
  return words;
}

bool isSentencePunctuation(char32_t code) {
  switch (code) {
    case '.': case ',': case ';': case ':': case '!': case '?':
    case 0x3002: case 0x3001: case 0xff0c: case 0xff0e: case 0xff1b:
    case 0xff1a: case 0xff01: case 0xff1f: case 0x2026:
      return true;
    default:
      return false;
  }
}

// A word ends before a sentence's punctuation and may be wrapped in emphasis
// or name the value of a key=value flag.
std::string word(std::string_view text) {
  std::string bare(text);
  while (!bare.empty()) {
    const char32_t last = codePointBefore(bare, bare.size());
    if (!isSentencePunctuation(last)) break;
    size_t start = bare.size() - 1;
    while (start > 0 && (static_cast<unsigned char>(bare[start]) & 0xc0) == 0x80) start--;
    bare.resize(start);
  }

  // Closing '*'s go.
  while (!bare.empty() && bare.back() == '*') bare.pop_back();

  // Opening ones too, unless a glob's "*/" or "*." follows.
  size_t leadingStars = 0;
  while (leadingStars < bare.size() && bare[leadingStars] == '*') leadingStars++;
  if (leadingStars > 0 && leadingStars < bare.size()) {
    const char next = bare[leadingStars];
    if (next != '*' && next != '/' && next != '.' && next != '\\') bare = bare.substr(leadingStars);
  }

  // A key=value flag names its value.
  size_t equals = 0;
  while (equals < bare.size()) {
    const char c = bare[equals];
    if (c == '=') break;
    if (!(isAsciiLetter(c) || isAsciiDigit(c) || c == '_' || c == '-')) break;
    equals++;
  }
  if (equals > 0 && equals < bare.size() && bare[equals] == '=') bare = bare.substr(equals + 1);
  return bare;
}

std::vector<std::string> mentions(std::string_view line) {
  if (!hasAssetExtension(line) && line.find("/`") == std::string_view::npos &&
      line.find("\\`") == std::string_view::npos)
    return {};
  std::vector<std::string> out;
  for (const Token &token : tokenize(line)) {
    if (token.spanGroup == 4 || token.spanGroup == 5) {
      std::string target = token.content;
      if (token.spanGroup == 5) {
        // Drop a link title: whitespace then a quoted string at the end.
        if (target.size() >= 2 && target.back() == '"') {
          const size_t close = target.size() - 1;
          const size_t open = target.rfind('"', close - 1);
          if (open != std::string::npos && open > 0 && isSpace(target[open - 1]) &&
              target.substr(open + 1, close - open - 1).find('\n') == std::string::npos) {
            target = target.substr(0, open - 1);
          }
        }
      }
      target = trim(target);
      const bool fileScheme = target.size() >= 5 && toLower(target.substr(0, 5)) == "file:";
      if (fileScheme) {
        out.push_back(target);
      } else {
        const auto decoded = decodeURIComponent(target);
        out.push_back(decoded ? *decoded : target);
      }
      continue;
    }
    const std::string span = trim(token.spanGroup ? token.content : token.wordContent);
    if (!containsSpace(span)) {
      out.push_back(token.spanGroup == 1 ? span : word(span));
      continue;
    }
    out.push_back(span);
    for (const std::string &part : wordTokens(span)) out.push_back(word(part));
  }
  return out;
}

// --- mention to path --------------------------------------------------------

std::optional<std::string> mentionPath(const std::string &mention, const PathFlavor &flavor,
                                       const std::optional<std::string> &home) {
  std::optional<std::string> file;
  const bool glob = mention.find_first_of("*?") != std::string::npos;
  const bool prefixed = !mention.empty() && (mention[0] == '@' || mention[0] == '-');
  if (glob || prefixed) {
    file = std::nullopt;
  } else if (mention.size() >= 5 && toLower(mention.substr(0, 5)) == "file:") {
    file = fileURLPath(mention);
  } else {
    file = mention;
  }
  if (!file || networkPath(*file)) return std::nullopt;
  if (file->size() >= 3 && isAsciiLetter((*file)[0]) && (*file)[1] == ':' &&
      ((*file)[2] == '\\' || (*file)[2] == '/')) {
    return flavor.isWindows() ? file : std::nullopt;
  }
  // Other schemes, such as http:, data: and media:, name no server file.
  if (!file->empty() && isAsciiLetter((*file)[0])) {
    size_t scheme = 1;
    while (scheme < file->size() && (isAsciiLetter((*file)[scheme]) || isAsciiDigit((*file)[scheme]) ||
                                    (*file)[scheme] == '+' || (*file)[scheme] == '-' || (*file)[scheme] == '.'))
      scheme++;
    if (scheme < file->size() && (*file)[scheme] == ':') return std::nullopt;
  }
  if (file->size() >= 2 && (*file)[0] == '~' && ((*file)[1] == '\\' || (*file)[1] == '/')) {
    if (!home) return std::nullopt;
    return flavor.join({*home, file->substr(2)});
  }
  return file;
}

// The project-rooted and project-folder forms of a path.
std::vector<std::string> stitched(const std::string &file, const std::string &directory, const PathFlavor &flavor) {
  const std::string relative = flavor.relative(directory, file);
  if (flavor.isAbsolute(file) && !relative.starts_with("..") && !flavor.isAbsolute(relative)) return {};
  std::string withoutDrive = file;
  if (withoutDrive.size() >= 2 && isAsciiLetter(withoutDrive[0]) && withoutDrive[1] == ':') {
    withoutDrive = withoutDrive.substr(2);
  }
  std::vector<std::string> parts;
  std::string current;
  for (const char c : withoutDrive) {
    if (c == '\\' || c == '/') {
      if (!current.empty() && current != ".") parts.push_back(current);
      current.clear();
    } else {
      current.push_back(c);
    }
  }
  if (!current.empty() && current != ".") parts.push_back(current);
  const std::string projectName = flavor.basename(directory);
  int64_t project = -1;
  for (int64_t index = static_cast<int64_t>(parts.size()) - 2; index >= 0; index--) {
    if (parts[static_cast<size_t>(index)] == projectName) {
      project = index;
      break;
    }
  }
  std::vector<std::string> out;
  if (flavor.isAbsolute(file)) {
    std::vector<std::string> joined = {directory};
    joined.insert(joined.end(), parts.begin(), parts.end());
    out.push_back(flavor.join(joined));
  }
  if (project != -1) {
    std::vector<std::string> joined = {directory};
    joined.insert(joined.end(), parts.begin() + project + 1, parts.end());
    out.push_back(flavor.join(joined));
  }
  return out;
}

}  // namespace

std::string_view toString(AssetType type) {
  switch (type) {
    case AssetType::image: return "image";
    case AssetType::video: return "video";
    case AssetType::audio: return "audio";
    case AssetType::document: return "document";
  }
  return "document";
}

const std::map<std::string, std::string> &assetExtensions() { return extensions(); }

// --- PathFlavor -------------------------------------------------------------

bool PathFlavor::isSeparator(char value) const { return windows_ ? (value == '/' || value == '\\') : value == '/'; }

bool PathFlavor::isAbsolute(std::string_view path) const {
  if (!windows_) return path.starts_with("/");
  if (path.size() >= 3 && isAsciiLetter(path[0]) && path[1] == ':' && isSeparator(path[2])) return true;
  return !path.empty() && isSeparator(path[0]);
}

std::vector<std::string> PathFlavor::split(std::string_view path) const {
  std::vector<std::string> parts;
  std::string current;
  for (const char c : path) {
    if (isSeparator(c)) {
      parts.push_back(current);
      current.clear();
    } else {
      current.push_back(c);
    }
  }
  parts.push_back(current);
  return parts;
}

std::string PathFlavor::normalize(std::string_view path) const {
  std::string prefix;
  bool rooted = false;
  std::string rest(path);
  if (windows_) {
    if (rest.size() >= 2 && isAsciiLetter(rest[0]) && rest[1] == ':') {
      prefix = rest.substr(0, 2);
      rest = rest.substr(2);
      rooted = !rest.empty() && isSeparator(rest[0]);
    } else if (rest.starts_with("\\\\") || rest.starts_with("//")) {
      // UNC: keep the server and share as the root prefix.
      const std::vector<std::string> unc = split(rest.substr(2));
      std::vector<std::string> kept;
      for (const auto &part : unc) {
        if (part.empty()) continue;
        kept.push_back(part);
        if (kept.size() == 2) break;
      }
      prefix = "\\\\";
      for (size_t index = 0; index < kept.size(); index++) {
        if (index > 0) prefix += "\\";
        prefix += kept[index];
      }
      size_t consumed = 2;
      for (const auto &part : kept) consumed += part.size() + 1;
      rest = rest.substr(std::min(consumed, rest.size()));
      rooted = true;
    } else if (!rest.empty() && isSeparator(rest[0])) {
      rooted = true;
    }
  } else {
    rooted = rest.starts_with("/");
  }
  std::vector<std::string> stack;
  for (const auto &part : split(rest)) {
    if (part.empty() || part == ".") continue;
    if (part == "..") {
      if (!stack.empty() && stack.back() != "..") {
        stack.pop_back();
      } else if (!rooted) {
        stack.push_back(part);
      }
      continue;
    }
    stack.push_back(part);
  }
  std::string out = prefix;
  if (rooted) out += separator();
  for (size_t index = 0; index < stack.size(); index++) {
    if (index > 0) out += separator();
    out += stack[index];
  }
  if (out.empty()) return rooted ? std::string(1, separator()) : ".";
  return out;
}

std::string PathFlavor::join(const std::vector<std::string> &parts) const {
  std::string combined;
  for (const auto &part : parts) {
    if (part.empty()) continue;
    if (!combined.empty()) combined += separator();
    combined += part;
  }
  return normalize(combined);
}

std::string PathFlavor::resolve(std::string_view from, std::string_view to) const {
  if (isAbsolute(to)) return normalize(to);
  return normalize(join({std::string(from), std::string(to)}));
}

std::string PathFlavor::relative(std::string_view from, std::string_view to) const {
  const std::string target = isAbsolute(to) ? normalize(to) : resolve(from, to);
  const std::string base = isAbsolute(from) ? normalize(from) : resolve(to, from);
  std::vector<std::string> baseParts = split(base);
  std::vector<std::string> targetParts = split(target);
  const auto clean = [](std::vector<std::string> &parts) {
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const std::string &p) { return p.empty(); }), parts.end());
  };
  clean(baseParts);
  clean(targetParts);
  size_t common = 0;
  while (common < baseParts.size() && common < targetParts.size()) {
    const std::string a = windows_ ? toLower(baseParts[common]) : baseParts[common];
    const std::string b = windows_ ? toLower(targetParts[common]) : targetParts[common];
    if (a != b) break;
    common++;
  }
  std::string out;
  for (size_t index = common; index < baseParts.size(); index++) {
    if (!out.empty()) out += separator();
    out += "..";
  }
  for (size_t index = common; index < targetParts.size(); index++) {
    if (!out.empty()) out += separator();
    out += targetParts[index];
  }
  return out;
}

std::string PathFlavor::basename(std::string_view path) const {
  size_t end = path.size();
  while (end > 0 && isSeparator(path[end - 1])) end--;
  size_t start = end;
  while (start > 0 && !isSeparator(path[start - 1])) start--;
  return std::string(path.substr(start, end - start));
}

std::string PathFlavor::extname(std::string_view path) const {
  const std::string name = basename(path);
  if (name == "." || name == "..") return "";
  const size_t dot = name.find_last_of('.');
  if (dot == std::string::npos || dot == 0) return "";
  return name.substr(dot);
}

PathFlavor pathFlavor(std::string_view directory) {
  const bool windows = (directory.size() >= 3 && isAsciiLetter(directory[0]) && directory[1] == ':' &&
                        (directory[2] == '\\' || directory[2] == '/')) ||
                       directory.starts_with("\\\\");
  return PathFlavor(windows);
}

std::optional<std::string> assetMime(std::string_view name, const PathFlavor &flavor) {
  const auto found = extensions().find(toLower(flavor.extname(name)));
  if (found == extensions().end()) return std::nullopt;
  return found->second;
}

std::optional<std::string> assetMime(std::string_view name) { return assetMime(name, PathFlavor(false)); }

std::optional<AssetType> assetType(std::string_view mime, std::optional<std::string_view> name) {
  // Parameters, as in "audio/ogg; codecs=opus", do not change the type.
  const std::string type = toLower(trim(mime.substr(0, mime.find(';'))));
  if (type.starts_with("image/")) return AssetType::image;
  if (type.starts_with("video/")) return AssetType::video;
  if (type.starts_with("audio/")) return AssetType::audio;
  if (documentMimes().contains(type)) return AssetType::document;
  if (!type.empty() && type != "application/octet-stream") return std::nullopt;
  if (!name) return std::nullopt;
  const auto sniffed = assetMime(*name);
  if (!sniffed) return std::nullopt;
  return assetType(*sniffed);
}

bool networkPath(std::string_view file) {
  return file.size() >= 2 && (file[0] == '\\' || file[0] == '/') && (file[1] == '\\' || file[1] == '/');
}

std::optional<std::string> fileURLPath(std::string_view mention) {
  if (mention.size() < 5 || toLower(std::string(mention.substr(0, 5))) != "file:") return std::nullopt;
  std::string rest(mention.substr(5));
  if (rest.find('#') != std::string::npos) return std::nullopt;
  std::string host;
  std::string pathname;
  if (rest.starts_with("//")) {
    rest = rest.substr(2);
    const size_t slash = rest.find('/');
    host = slash == std::string::npos ? rest : rest.substr(0, slash);
    pathname = slash == std::string::npos ? "/" : rest.substr(slash);
  } else {
    pathname = rest.empty() ? "/" : rest;
  }
  if (!host.empty()) return std::nullopt;
  const size_t query = pathname.find('?');
  if (query != std::string::npos) pathname = pathname.substr(0, query);
  const auto decoded = decodeURIComponent(pathname);
  if (!decoded) return std::nullopt;
  std::string result = *decoded;
  // /C:/... is how a Windows drive is written inside a file URL.
  if (result.size() >= 4 && result[0] == '/' && isAsciiLetter(result[1]) && result[2] == ':' && result[3] == '/') {
    result = result.substr(1);
  }
  return result;
}

std::vector<std::vector<Mention>> mentionedAssets(const std::vector<std::string> &texts, const std::string &directory,
                                                 const std::optional<std::string> &home) {
  const PathFlavor flavor = pathFlavor(directory);
  // The last absolute folder named, as in "saved to `~/renders/`: `a.png`".
  std::optional<std::string> folder;
  std::vector<std::vector<Mention>> result;
  for (const auto &text : texts) {
    std::vector<Mention> found;
    std::set<std::string> seen;
    for (const std::string &line : splitLines(stripFencedCode(text))) {
      for (const std::string &mention : mentions(line)) {
        const auto file = mentionPath(mention, flavor, home);
        if (!file) continue;
        const auto mime = assetMime(*file, flavor);
        if (!mime) {
          if (flavor.isAbsolute(*file) && endsWithSlash(mention)) folder = *file;
          continue;
        }
        if (seen.contains(*file) || networkPath(*file)) continue;
        std::vector<std::string> candidates;
        if (folder && !flavor.isAbsolute(*file)) candidates.push_back(flavor.join({*folder, *file}));
        candidates.push_back(flavor.resolve(directory, *file));
        const auto more = stitched(*file, directory, flavor);
        candidates.insert(candidates.end(), more.begin(), more.end());
        std::vector<std::string> unique;
        std::set<std::string> candidateSeen;
        for (const auto &candidate : candidates) {
          if (candidateSeen.insert(candidate).second) unique.push_back(candidate);
        }
        seen.insert(*file);
        found.push_back(Mention{mention, *mime, std::move(unique)});
      }
    }
    result.push_back(std::move(found));
  }
  return result;
}

}  // namespace lazycode::util::media
