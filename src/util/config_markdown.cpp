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
      return Frontmatter{pos, frontEnd, lineStart + 3};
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

Json parseFrontmatter(const std::string &front) {
  const std::vector<std::string> lines = splitLines(front);
  Json data = Json::object();
  size_t i = 0;
  while (i < lines.size()) {
    const std::string &line = lines[i];
    const std::string trimmed = trim(line);
    if (trimmed.empty() || trimmed[0] == '#') {
      ++i;
      continue;
    }
    if (!line.empty() && (line[0] == ' ' || line[0] == '\t')) {
      throw std::runtime_error("invalid YAML: unexpected indentation");
    }
    std::string key;
    std::string value;
    if (!splitEntry(line, key, value, true)) throw std::runtime_error("invalid YAML: expected entry");
    if (!value.empty() && (value[0] == '|' || value[0] == '>')) {
      const bool folded = value[0] == '>';
      size_t at = 1;
      char chomp = 0;
      if (at < value.size() && (value[at] == '+' || value[at] == '-')) {
        chomp = value[at];
        ++at;
      }
      while (at < value.size() && value[at] >= '0' && value[at] <= '9') ++at;
      const std::string rest = trim(value.substr(at));
      if (!rest.empty() && rest[0] != '#') throw std::runtime_error("invalid YAML: bad block scalar header");
      std::vector<std::string> contentLines;
      size_t next = i + 1;
      while (next < lines.size()) {
        const std::string &candidate = lines[next];
        if (candidate.empty()) {
          contentLines.push_back(candidate);
          ++next;
          continue;
        }
        if (candidate[0] == ' ' || candidate[0] == '\t') {
          contentLines.push_back(candidate);
          ++next;
          continue;
        }
        break;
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
      data[key] = text;
      i = next;
      continue;
    }
    if (!value.empty() && (value[0] == '[' || value[0] == '{')) {
      std::string collected = value;
      FlowScan scan = scanFlow(value, {});
      while (scan.status == FlowStatus::Open) {
        ++i;
        if (i >= lines.size()) throw std::runtime_error("invalid YAML: unclosed flow collection");
        collected += "\n" + lines[i];
        scan = scanFlow(lines[i], scan.state);
      }
      if (scan.status != FlowStatus::Closed) throw std::runtime_error("invalid YAML: bad flow collection");
      FlowParser parser(collected);
      data[key] = parser.parseDocument();
      ++i;
      continue;
    }
    data[key] = parsePlainTopLevel(value);
    ++i;
  }
  return data;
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
