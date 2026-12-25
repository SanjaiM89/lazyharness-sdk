#include "util/config_markdown.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace lazycode::util::config_markdown {
namespace {

bool isSpace(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

std::string trim(std::string_view value) {
  size_t start = 0;
  size_t end = value.size();
  while (start < end && isSpace(value[start])) ++start;
  while (end > start && isSpace(value[end - 1])) --end;
  return std::string(value.substr(start, end - start));
}

bool startsWith(std::string_view text, std::string_view prefix) {
  return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

struct Frontmatter {
  size_t frontStart = 0;
  size_t frontEnd = 0;
  size_t closeEnd = 0;
};

std::optional<Frontmatter> findFrontmatter(std::string_view content) {
  size_t pos = 0;
  if (startsWith(content, "---\r\n")) {
    pos = 5;
  } else if (startsWith(content, "---\n")) {
    pos = 4;
  } else {
    return std::nullopt;
  }
  size_t lineStart = pos;
  while (lineStart <= content.size()) {
    const size_t newline = content.find('\n', lineStart);
    const size_t lineEnd = newline == std::string_view::npos ? content.size() : newline;
    size_t length = lineEnd - lineStart;
    if (length > 0 && content[lineStart + length - 1] == '\r') --length;
    if (length >= 3 && content.substr(lineStart, 3) == "---") {
      if (lineStart == pos) return std::nullopt;
      size_t frontEnd = lineStart - 1;  // the newline before the closing delimiter
      if (frontEnd > pos && content[frontEnd - 1] == '\r') --frontEnd;
      const size_t closeEnd = newline == std::string_view::npos ? content.size() : newline + 1;
      return Frontmatter{pos, frontEnd, closeEnd};
    }
    if (newline == std::string_view::npos) break;
    lineStart = newline + 1;
  }
  return std::nullopt;
}

std::vector<std::string> splitLines(const std::string &text) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t newline = text.find('\n', start);
    size_t end = newline == std::string::npos ? text.size() : newline;
    size_t length = end - start;
    if (length > 0 && text[start + length - 1] == '\r') --length;
    lines.push_back(text.substr(start, length));
    if (newline == std::string::npos) break;
    start = newline + 1;
  }
  return lines;
}

bool isKeyStart(char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
}

bool isKeyChar(char ch) {
  return isKeyStart(ch) || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-';
}

// Matches `^([a-zA-Z_][a-zA-Z0-9_.-]*)\s*:\s*(.*)$` and returns key/value.
bool splitEntry(const std::string &line, std::string &key, std::string &value, bool trimValue) {
  if (line.empty() || !isKeyStart(line[0])) return false;
  size_t at = 1;
  while (at < line.size() && isKeyChar(line[at])) ++at;
  const size_t keyEnd = at;
  while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
  if (at >= line.size() || line[at] != ':') return false;
  key = line.substr(0, keyEnd);
  ++at;
  while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
  std::string rest = line.substr(at);
  if (!trimValue) rest = trim(rest);
  value = std::move(rest);
  return true;
}

struct FlowState {
  std::vector<char> stack;
  char quote = 0;
};

enum class FlowStatus { Open, Closed, Trailing, Invalid };

struct FlowScan {
  FlowStatus status = FlowStatus::Open;
  FlowState state;
};

FlowScan scanFlow(std::string_view text, FlowState initial) {
  FlowState state = initial;
  for (size_t i = 0; i < text.size(); ++i) {
    const char ch = text[i];
    if (state.quote == '"') {
      if (ch == '\\') {
        ++i;
        continue;
      }
      if (ch == '"') state.quote = 0;
      continue;
    }
    if (state.quote == '\'') {
      if (ch == '\'') {
        if (i + 1 < text.size() && text[i + 1] == '\'') {
          ++i;
          continue;
        }
        state.quote = 0;
      }
      continue;
    }
    const bool delimiterBefore = i == 0 || isSpace(text[i - 1]) || text[i - 1] == '[' || text[i - 1] == '{' ||
                                 text[i - 1] == ',' || text[i - 1] == ':';
    if ((ch == '"' || ch == '\'') && delimiterBefore) {
      state.quote = ch;
      continue;
    }
    if (ch == '#' && (i == 0 || isSpace(text[i - 1]))) break;
    if (ch == '[') {
      state.stack.push_back(']');
      continue;
    }
    if (ch == '{') {
      state.stack.push_back('}');
      continue;
    }
    if (ch == ']' || ch == '}') {
      if (state.stack.empty() || state.stack.back() != ch) return FlowScan{FlowStatus::Invalid, {}};
      state.stack.pop_back();
      if (state.stack.empty()) {
        const std::string rest = trim(text.substr(i + 1));
        if (rest.empty() || rest[0] == '#') return FlowScan{FlowStatus::Closed, {}};
        return FlowScan{FlowStatus::Trailing, {}};
      }
    }
  }
  return FlowScan{FlowStatus::Open, state};
}

std::string stripComment(const std::string &text) {
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '#' && (i == 0 || isSpace(text[i - 1]))) return trim(text.substr(0, i));
  }
  return trim(text);
}

bool isValidYaml(const std::string &line) {
  std::string key;
  std::string value;
  if (!splitEntry(line, key, value, true)) return false;
  if (value.empty()) return true;
  if (value[0] == '|' || value[0] == '>') {
    size_t at = 1;
    if (at < value.size() && (value[at] == '+' || value[at] == '-')) ++at;
    while (at < value.size() && value[at] >= '0' && value[at] <= '9') ++at;
    const std::string rest = trim(value.substr(at));
    return rest.empty() || rest[0] == '#';
  }
  if (value[0] == '[' || value[0] == '{') {
    return scanFlow(value, {}).status == FlowStatus::Closed;
  }
  const std::string scalar = stripComment(value);
  for (size_t i = 0; i < scalar.size(); ++i) {
    if (scalar[i] == ':' && (i + 1 == scalar.size() || isSpace(scalar[i + 1]))) return false;
  }
  return true;
}

bool looksLikeNumber(const std::string &text) {
  if (text.empty()) return false;
  size_t at = 0;
  if (text[at] == '+' || text[at] == '-') ++at;
  bool digits = false;
  while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
    digits = true;
    ++at;
  }
  if (at < text.size() && text[at] == '.') {
    ++at;
    while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
      digits = true;
      ++at;
    }
  }
  return digits && at == text.size();
}

Json plainValue(const std::string &raw) {
  const std::string token = trim(raw);
  if (token.empty()) throw std::runtime_error("invalid YAML: empty scalar");
  if (token == "true") return Json(true);
  if (token == "false") return Json(false);
  if (token == "null" || token == "~") return Json(nullptr);
  if (looksLikeNumber(token)) {
    if (token.find('.') != std::string::npos) return Json(std::stod(token));
    try {
      return Json(static_cast<long long>(std::stoll(token)));
    } catch (...) {
      return Json(std::stod(token));
    }
  }
  return Json(token);
}

class FlowParser {
 public:
  explicit FlowParser(const std::string &input) : input_(input) {}

  Json parseDocument() {
    Json value = parseValue();
    skipWhitespace();
    if (pos_ < input_.size()) throw std::runtime_error("invalid YAML: trailing content");
    return value;
  }

 private:
  [[noreturn]] void fail() const { throw std::runtime_error("invalid YAML: flow collection"); }

  void skipWhitespace() {
    while (pos_ < input_.size()) {
      const char ch = input_[pos_];
      if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
        ++pos_;
        continue;
      }
      if (ch == '#' && (pos_ == 0 || isSpace(input_[pos_ - 1]))) {
        while (pos_ < input_.size() && input_[pos_] != '\n') ++pos_;
        continue;
      }
      break;
    }
  }

  std::string parseDouble() {
    ++pos_;  // opening quote
    std::string out;
    while (pos_ < input_.size()) {
      const char ch = input_[pos_++];
      if (ch == '"') return out;
      if (ch != '\\') {
        out.push_back(ch);
        continue;
      }
      if (pos_ >= input_.size()) fail();
      const char next = input_[pos_++];
      switch (next) {
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        default: out.push_back(next); break;
      }
    }
    fail();
  }

  std::string parseSingle() {
    ++pos_;  // opening quote
    std::string out;
    while (pos_ < input_.size()) {
      const char ch = input_[pos_++];
      if (ch == '\'') {
        if (pos_ < input_.size() && input_[pos_] == '\'') {
          ++pos_;
          out.push_back('\'');
          continue;
        }
        return out;
      }
      out.push_back(ch);
    }
    fail();
  }

  Json parsePlain(bool stopAtColon) {
    const size_t start = pos_;
    while (pos_ < input_.size()) {
      const char ch = input_[pos_];
      if (ch == ',' || ch == ']' || ch == '}' || ch == '\n' || ch == '\r') break;
      if (stopAtColon && ch == ':') break;
      if (ch == '#' && pos_ > start && isSpace(input_[pos_ - 1])) break;
      ++pos_;
    }
    const std::string token = trim(std::string_view(input_).substr(start, pos_ - start));
    if (token.empty()) fail();
    return plainValue(token);
  }

  std::string parseKey() {
    skipWhitespace();
    if (pos_ >= input_.size()) fail();
    std::string key;
    if (input_[pos_] == '"') {
      key = parseDouble();
    } else if (input_[pos_] == '\'') {
      key = parseSingle();
    } else {
      const size_t start = pos_;
      while (pos_ < input_.size() && input_[pos_] != ':' && input_[pos_] != ',' && input_[pos_] != '}' &&
             input_[pos_] != '\n')
        ++pos_;
      key = trim(std::string_view(input_).substr(start, pos_ - start));
      if (key.empty()) fail();
    }
    skipWhitespace();
    if (pos_ >= input_.size() || input_[pos_] != ':') fail();
    ++pos_;
    return key;
  }

  Json parseMap() {
    ++pos_;  // {
    Json object = Json::object();
    skipWhitespace();
    if (pos_ < input_.size() && input_[pos_] == '}') {
      ++pos_;
      return object;
    }
    while (true) {
      const std::string key = parseKey();
      Json value = parseValue();
      object[key] = std::move(value);
      skipWhitespace();
      if (pos_ >= input_.size()) fail();
      if (input_[pos_] == ',') {
        ++pos_;
        skipWhitespace();
        if (pos_ < input_.size() && input_[pos_] == '}') {
          ++pos_;
          return object;
        }
        continue;
      }
      if (input_[pos_] == '}') {
        ++pos_;
        return object;
      }
      fail();
    }
  }

  Json parseSequence() {
    ++pos_;  // [
    Json array = Json::array();
    skipWhitespace();
    if (pos_ < input_.size() && input_[pos_] == ']') {
      ++pos_;
      return array;
    }
    while (true) {
      array.push_back(parseValue());
      skipWhitespace();
      if (pos_ >= input_.size()) fail();
      if (input_[pos_] == ',') {
        ++pos_;
        skipWhitespace();
        if (pos_ < input_.size() && input_[pos_] == ']') {
          ++pos_;
          return array;
        }
        continue;
      }
      if (input_[pos_] == ']') {
        ++pos_;
        return array;
      }
      fail();
    }
  }

  Json parseValue() {
    skipWhitespace();
    if (pos_ >= input_.size()) fail();
    const char ch = input_[pos_];
    if (ch == '{') return parseMap();
    if (ch == '[') return parseSequence();
    if (ch == '"') return Json(parseDouble());
    if (ch == '\'') return Json(parseSingle());
    return parsePlain(false);
  }

  const std::string &input_;
  size_t pos_ = 0;
};

Json parsePlainTopLevel(const std::string &value) {
  if (value.empty()) return Json(nullptr);
  if (value[0] == '"') {
    FlowParser parser(value);
    return parser.parseDocument();
  }
  if (value[0] == '\'') {
    FlowParser parser(value);
    return parser.parseDocument();
  }
  const std::string scalar = stripComment(value);
  for (size_t i = 0; i < scalar.size(); ++i) {
    if (scalar[i] == ':' && (i + 1 == scalar.size() || isSpace(scalar[i + 1]))) {
      throw std::runtime_error("invalid YAML: unquoted colon");
    }
  }
  if (scalar.empty()) return Json(nullptr);
  return plainValue(scalar);
}

bool isSequenceLine(const std::string &content) {
  return !content.empty() && content[0] == '-' && (content.size() == 1 || content[1] == ' ' || content[1] == '\t');
}

bool splitBlockEntry(const std::string &content, std::string &key, std::string &value) {
  if (content.empty()) return false;
  size_t colon = std::string::npos;
  size_t keyStart = 0;
  size_t keyEnd = 0;
  if (content[0] == '"' || content[0] == '\'') {
    const char quote = content[0];
    size_t at = 1;
    std::string decoded;
    while (at < content.size()) {
      const char ch = content[at++];
      if (quote == '"' && ch == '\\') {
        if (at >= content.size()) return false;
        decoded.push_back(content[at++]);
        continue;
      }
      if (ch == quote) {
        if (quote == '\'' && at < content.size() && content[at] == '\'') {
          decoded.push_back('\'');
          ++at;
          continue;
        }
        break;
      }
      decoded.push_back(ch);
    }
    if (at > content.size() || decoded.empty()) return false;
    while (at < content.size() && (content[at] == ' ' || content[at] == '\t')) ++at;
    if (at >= content.size() || content[at] != ':') return false;
    key = decoded;
    value = trim(content.substr(at + 1));
    return true;
  }
  for (size_t at = 0; at < content.size(); ++at) {
    if (content[at] != ':') continue;
    if (at + 1 == content.size() || content[at + 1] == ' ' || content[at + 1] == '\t') {
      colon = at;
      break;
    }
  }
  if (colon == std::string::npos) return false;
  keyEnd = colon;
  while (keyEnd > keyStart && (content[keyEnd - 1] == ' ' || content[keyEnd - 1] == '\t')) --keyEnd;
  if (keyEnd == keyStart) return false;
  key = content.substr(keyStart, keyEnd - keyStart);
  value = trim(content.substr(colon + 1));
  return true;
}

class BlockParser {
 public:
  explicit BlockParser(const std::vector<std::string> &lines) : lines_(lines) {}

  Json parseDocument() {
    skipIgnorable();
    if (pos_ >= lines_.size()) return Json::object();
    if (indentOf(lines_[pos_]) != 0) throw std::runtime_error("invalid YAML: unexpected indentation");
    Json value = parseNode(0);
    skipIgnorable();
    if (pos_ < lines_.size()) throw std::runtime_error("invalid YAML: unexpected content");
    return value;
  }

 private:
  const std::vector<std::string> &lines_;
  size_t pos_ = 0;

  size_t indentOf(const std::string &line) const {
    size_t count = 0;
    while (count < line.size()) {
      if (line[count] == ' ') {
        ++count;
        continue;
      }
      if (line[count] == '\t') throw std::runtime_error("invalid YAML: tab indentation");
      break;
    }
    return count;
  }

  void skipIgnorable() {
    while (pos_ < lines_.size()) {
      const std::string trimmed = trim(lines_[pos_]);
      if (!trimmed.empty() && trimmed[0] != '#') break;
      ++pos_;
    }
  }

  static Json parseScalar(const std::string &raw) {
    return parsePlainTopLevel(raw);
  }

  Json parseFlow(std::string collected) {
    FlowScan scan = scanFlow(collected, {});
    while (scan.status == FlowStatus::Open) {
      if (pos_ >= lines_.size()) throw std::runtime_error("invalid YAML: unclosed flow collection");
      collected += "\n" + lines_[pos_++];
      scan = scanFlow(lines_[pos_ - 1], scan.state);
    }
    if (scan.status != FlowStatus::Closed) throw std::runtime_error("invalid YAML: bad flow collection");
    FlowParser parser(collected);
    return parser.parseDocument();
  }

  Json parseBlockScalar(const std::string &header, size_t ownerIndent) {
    const bool folded = header[0] == '>';
    size_t at = 1;
    char chomp = 0;
    if (at < header.size() && (header[at] == '+' || header[at] == '-')) {
      chomp = header[at];
      ++at;
    }
    while (at < header.size() && header[at] >= '0' && header[at] <= '9') ++at;
    const std::string rest = trim(header.substr(at));
    if (!rest.empty() && rest[0] != '#') throw std::runtime_error("invalid YAML: bad block scalar header");
    std::vector<std::string> contentLines;
    while (pos_ < lines_.size()) {
      const std::string &candidate = lines_[pos_];
      if (candidate.empty()) {
        contentLines.push_back(candidate);
        ++pos_;
        continue;
      }
      const size_t indent = indentOf(candidate);
      if (indent <= ownerIndent) break;
      contentLines.push_back(candidate);
      ++pos_;
    }
    size_t indent = std::string::npos;
    for (const auto &entry : contentLines) {
      if (entry.empty()) continue;
      size_t count = 0;
      while (count < entry.size() && (entry[count] == ' ' || entry[count] == '\t')) ++count;
      indent = indent == std::string::npos ? count : std::min(indent, count);
    }
    if (indent == std::string::npos) indent = 0;
    std::string text;
    for (size_t index = 0; index < contentLines.size(); ++index) {
      std::string entry = contentLines[index];
      if (!entry.empty()) entry.erase(0, std::min(indent, entry.size()));
      if (index > 0) text += folded ? " " : "\n";
      text += entry;
    }
    if (chomp != '-' && !contentLines.empty()) {
      if (!folded) text += "\n";
    }
    if (chomp == '-') {
      while (!text.empty() && text.back() == '\n') text.pop_back();
    }
    return Json(text);
  }

  Json parseValue(const std::string &raw, size_t ownerIndent) {
    const std::string value = trim(raw);
    if (value.empty() || value[0] == '#') {
      skipIgnorable();
      if (pos_ < lines_.size()) {
        const size_t nextIndent = indentOf(lines_[pos_]);
        if (nextIndent > ownerIndent) return parseNode(nextIndent);
        if (nextIndent == ownerIndent && isSequenceLine(lines_[pos_].substr(nextIndent))) {
          return parseSequence(nextIndent);
        }
      }
      return Json(nullptr);
    }
    if (value[0] == '|' || value[0] == '>') return parseBlockScalar(value, ownerIndent);
    if (value[0] == '[' || value[0] == '{') return parseFlow(value);
    return parseScalar(value);
  }

  Json parseSequenceMapItem(const std::string &first, size_t seqIndent) {
    Json object = Json::object();
    std::string key;
    std::string raw;
    if (!splitBlockEntry(first, key, raw)) throw std::runtime_error("invalid YAML: expected mapping entry");
    const size_t itemIndent = seqIndent + 2;
    object[key] = parseValue(raw, itemIndent);
    while (true) {
      skipIgnorable();
      if (pos_ >= lines_.size()) break;
      const size_t actual = indentOf(lines_[pos_]);
      if (actual <= seqIndent) break;
      if (actual != itemIndent) throw std::runtime_error("invalid YAML: unexpected indentation");
      const std::string content = lines_[pos_].substr(actual);
      if (isSequenceLine(content)) break;
      std::string nestedKey;
      std::string nestedRaw;
      if (!splitBlockEntry(content, nestedKey, nestedRaw)) {
        throw std::runtime_error("invalid YAML: expected mapping entry");
      }
      ++pos_;
      object[nestedKey] = parseValue(nestedRaw, itemIndent);
    }
    return object;
  }

  Json parseSequence(size_t indent) {
    Json array = Json::array();
    while (true) {
      skipIgnorable();
      if (pos_ >= lines_.size()) break;
      const size_t actual = indentOf(lines_[pos_]);
      if (actual < indent) break;
      if (actual > indent) throw std::runtime_error("invalid YAML: unexpected indentation");
      const std::string content = lines_[pos_].substr(indent);
      if (!isSequenceLine(content)) break;
      std::string rest = content.size() > 1 ? content.substr(1) : std::string();
      size_t skip = 0;
      while (skip < rest.size() && (rest[skip] == ' ' || rest[skip] == '\t')) ++skip;
      rest = rest.substr(skip);
      ++pos_;
      if (rest.empty() || rest[0] == '#') {
        skipIgnorable();
        if (pos_ < lines_.size() && indentOf(lines_[pos_]) > indent) {
          array.push_back(parseNode(indentOf(lines_[pos_])));
        } else {
          array.push_back(Json(nullptr));
        }
        continue;
      }
      if (rest[0] == '|' || rest[0] == '>') {
        array.push_back(parseBlockScalar(rest, indent));
        continue;
      }
      if (rest[0] == '[' || rest[0] == '{') {
        array.push_back(parseFlow(rest));
        continue;
      }
      std::string key;
      std::string raw;
      if (splitBlockEntry(rest, key, raw)) {
        array.push_back(parseSequenceMapItem(rest, indent));
        continue;
      }
      array.push_back(parseScalar(rest));
    }
    return array;
  }

  Json parseMapping(size_t indent) {
    Json object = Json::object();
    while (true) {
      skipIgnorable();
      if (pos_ >= lines_.size()) break;
      const size_t actual = indentOf(lines_[pos_]);
      if (actual < indent) break;
      if (actual > indent) throw std::runtime_error("invalid YAML: unexpected indentation");
      const std::string content = lines_[pos_].substr(indent);
      if (isSequenceLine(content)) throw std::runtime_error("invalid YAML: unexpected sequence");
      std::string key;
      std::string value;
      if (!splitBlockEntry(content, key, value)) throw std::runtime_error("invalid YAML: expected entry");
      ++pos_;
      object[key] = parseValue(value, indent);
    }
    return object;
  }

  Json parseNode(size_t indent) {
    skipIgnorable();
    if (pos_ >= lines_.size()) return Json(nullptr);
    const size_t actual = indentOf(lines_[pos_]);
    if (actual < indent) return Json(nullptr);
    if (actual != indent) throw std::runtime_error("invalid YAML: unexpected indentation");
    const std::string content = lines_[pos_].substr(indent);
    if (isSequenceLine(content)) return parseSequence(indent);
    return parseMapping(indent);
  }
};

Json parseFrontmatter(const std::string &front) {
  const std::vector<std::string> lines = splitLines(front);
  BlockParser parser(lines);
  return parser.parseDocument();
}
}  // namespace

Parsed parse(std::string_view content) {
  const auto fm = findFrontmatter(content);
  if (!fm) return Parsed{Json::object(), std::string(content)};
  const std::string front(content.substr(fm->frontStart, fm->frontEnd - fm->frontStart));
  try {
    return Parsed{parseFrontmatter(front), std::string(content.substr(fm->closeEnd))};
  } catch (...) {
    const std::string repaired = sanitize(content);
    const auto repairedFm = findFrontmatter(repaired);
    if (!repairedFm) throw;
    const std::string repairedFront(repaired.substr(repairedFm->frontStart,
                                                   repairedFm->frontEnd - repairedFm->frontStart));
    return Parsed{parseFrontmatter(repairedFront), std::string(repaired.substr(repairedFm->closeEnd))};
  }
}

std::optional<Parsed> parseOption(std::string_view content) {
  try {
    return parse(content);
  } catch (...) {
    return std::nullopt;
  }
}

Json joinLegacyVariant(const Json &data) {
  if (!data.is_object()) return data;
  const auto model = data.find("model");
  const auto variant = data.find("variant");
  if (model == data.end() || !model->is_string()) return data;
  const std::string modelText = model->get<std::string>();
  if (modelText.find('#') != std::string::npos) return data;
  if (variant == data.end() || !variant->is_string()) return data;
  const std::string variantText = variant->get<std::string>();
  if (variantText.empty() || variantText.find('#') != std::string::npos) return data;
  Json copy = data;
  copy["model"] = modelText + "#" + variantText;
  return copy;
}

std::string sanitize(std::string_view content) {
  const auto fm = findFrontmatter(content);
  if (!fm) return std::string(content);
  const std::string front(content.substr(fm->frontStart, fm->frontEnd - fm->frontStart));
  const std::vector<std::string> lines = splitLines(front);
  bool inFlow = false;
  FlowState flow;
  std::vector<std::string> result;
  for (const auto &line : lines) {
    if (inFlow) {
      const FlowScan scan = scanFlow(line, flow);
      if (scan.status == FlowStatus::Open) {
        flow = scan.state;
      } else {
        inFlow = false;
        flow = {};
      }
      result.push_back(line);
      continue;
    }
    const std::string trimmed = trim(line);
    if (trimmed.empty() || trimmed[0] == '#' || (!line.empty() && (line[0] == ' ' || line[0] == '\t'))) {
      result.push_back(line);
      continue;
    }
    std::string key;
    std::string value;
    if (!splitEntry(line, key, value, true)) {
      result.push_back(line);
      continue;
    }
    if (value.empty() || value[0] == '"' || value[0] == '\'') {
      result.push_back(line);
      continue;
    }
    if (value[0] == '[' || value[0] == '{') {
      const FlowScan scan = scanFlow(value, {});
      if (scan.status == FlowStatus::Open) {
        inFlow = true;
        flow = scan.state;
      }
      if (scan.status != FlowStatus::Trailing) {
        result.push_back(line);
        continue;
      }
      result.push_back(key + ": |-");
      result.push_back("  " + value);
      continue;
    }
    if (value.find(':') == std::string::npos || isValidYaml(line)) {
      result.push_back(line);
      continue;
    }
    result.push_back(key + ": |-");
    result.push_back("  " + value);
  }
  std::string joined;
  for (size_t i = 0; i < result.size(); ++i) {
    if (i > 0) joined += "\n";
    joined += result[i];
  }
  std::string out(content.substr(0, fm->frontStart));
  out += joined;
  out += content.substr(fm->frontEnd);
  return out;
}

}  // namespace lazycode::util::config_markdown
