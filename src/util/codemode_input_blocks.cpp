#include "util/codemode_input_blocks.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <utility>
#include <vector>

namespace lazycode::util::codemode_input_blocks {
namespace {

bool isSpace(unsigned char ch) {
  return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

std::string trim(const std::string &text) {
  size_t start = 0;
  size_t end = text.size();
  while (start < end && isSpace(static_cast<unsigned char>(text[start]))) ++start;
  while (end > start && isSpace(static_cast<unsigned char>(text[end - 1]))) --end;
  return text.substr(start, end - start);
}

std::string stripCR(const std::string &line) {
  if (!line.empty() && line.back() == '\r') return line.substr(0, line.size() - 1);
  return line;
}

std::vector<std::string> splitLines(const std::string &source) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (true) {
    const size_t at = source.find('\n', start);
    if (at == std::string::npos) {
      lines.push_back(source.substr(start));
      break;
    }
    lines.push_back(source.substr(start, at - start));
    start = at + 1;
  }
  return lines;
}

std::string joinLines(const std::vector<std::string> &lines, size_t begin, size_t end) {
  std::string out;
  for (size_t i = begin; i < end; ++i) {
    if (i > begin) out += '\n';
    out += lines[i];
  }
  return out;
}

Diagnostic diagnostic(int line, const std::string &message) {
  const Location location{line, 1};
  return Diagnostic{"ParseError", "SyntaxError: " + message + formatLocation(location), location};
}

}  // namespace

std::string formatLocation(const Location &location) {
  return "\n    at <program>:" + std::to_string(location.line) + ":" + std::to_string(location.column);
}

Parsed parse(const std::string &source) {
  // Lenient about spacing and the tag's quotes, as shell heredocs are.
  static const std::regex opener(
      R"(^\s*//\s*@input:\s*([A-Za-z_$][\w$]*)\s*<<\s*(['"]?)([A-Za-z_$][\w$]*)\2\s*$)");
  const std::vector<std::string> lines = splitLines(source);
  std::map<std::string, std::string> inputs;
  struct Opener {
    std::string tag;
    size_t index = 0;
  };
  std::vector<Opener> openers;
  std::vector<std::string> program;
  bool started = false;

  for (size_t index = 0; index < lines.size(); ++index) {
    std::smatch match;
    const std::string lineNoCR = stripCR(lines[index]);
    const bool matched = std::regex_match(lineNoCR, match, opener);
    const std::string tag = matched ? match[3].str() : std::string{};
    const std::string name = matched ? match[1].str() : std::string{};
    long close = -1;
    if (matched) {
      for (size_t at = index + 1; at < lines.size(); ++at) {
        if (stripCR(lines[at]) == tag) {
          close = static_cast<long>(at);
          break;
        }
      }
    }
    if (!matched || (close == -1 && started)) {
      if (!trim(lines[index]).empty()) started = true;
      program.push_back(lines[index]);
      continue;
    }
    if (inputs.contains(name)) {
      return ParseFailure{diagnostic(static_cast<int>(index) + 1, "duplicate input block name \"" + name + "\"")};
    }
    if (close == -1) {
      return ParseFailure{diagnostic(static_cast<int>(index) + 1,
                                     "input block \"" + name + "\" has no closing " + tag + " line")};
    }
    inputs[name] = stripCR(joinLines(lines, index + 1, static_cast<size_t>(close)));
    openers.push_back(Opener{tag, index});
    for (long i = index; i <= close; ++i) program.push_back("");
    index = static_cast<size_t>(close);
  }

  std::optional<Collision> collision;
  for (size_t index = 0; index < program.size(); ++index) {
    const std::string line = stripCR(program[index]);
    const Opener *found = nullptr;
    for (auto it = openers.rbegin(); it != openers.rend(); ++it) {
      if (it->tag == line && it->index < index) {
        found = &*it;
        break;
      }
    }
    if (found != nullptr) {
      collision = Collision{static_cast<int>(index) + 1, static_cast<int>(found->index) + 1};
      break;
    }
  }

  std::string code;
  for (size_t i = 0; i < program.size(); ++i) {
    if (i > 0) code += '\n';
    code += program[i];
  }
  ParseSuccess out;
  out.code = std::move(code);
  if (!inputs.empty()) out.inputs = std::move(inputs);
  out.collision = collision;
  return out;
}

Diagnostic explain(const ParseSuccess &parsed, const Diagnostic &error) {
  if (error.kind != "ParseError" || !parsed.collision) return error;
  const std::string marker = "\n    at ";
  const size_t at = error.message.find(marker);
  const std::string text = at == std::string::npos ? error.message : error.message.substr(0, at);
  const auto &collision = *parsed.collision;
  const std::string hint = " Line " + std::to_string(collision.line) + " equals the tag of the input block opened at line " +
                           std::to_string(collision.opener) + "; if the block ended early before line " +
                           std::to_string(collision.line) + ", pick a tag the text doesn't contain.";
  Diagnostic out = error;
  out.message = text + (text.ends_with(".") ? "" : ".") + hint + (at == std::string::npos ? "" : error.message.substr(at));
  return out;
}

}  // namespace lazycode::util::codemode_input_blocks
