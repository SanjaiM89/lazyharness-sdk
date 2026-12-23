#include "util/glob.hpp"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <regex>
#include <set>
#include <variant>

namespace lazycode::util::glob {
namespace {

std::string stripTrailingSlash(std::string_view value) {
  if (value.size() > 1 && value.ends_with('/')) return std::string(value.substr(0, value.size() - 1));
  return std::string(value);
}

std::vector<std::string> splitSegments(std::string_view value) {
  std::string text = stripTrailingSlash(value);
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    const size_t slash = text.find('/', start);
    if (slash == std::string::npos) {
      out.push_back(text.substr(start));
      break;
    }
    out.push_back(text.substr(start, slash - start));
    start = slash + 1;
  }
  return out;
}

// Expands {a,b} alternates and {1..9}/{a..z} ranges, respecting escapes and
// nesting. A brace group without a top-level comma or range stays literal.
std::vector<std::string> braceExpand(std::string_view pattern) {
  const size_t size = pattern.size();
  size_t open = std::string_view::npos;
  for (size_t index = 0; index < size; ++index) {
    if (pattern[index] == '\\') {
      ++index;
      continue;
    }
    if (pattern[index] == '{') {
      open = index;
      break;
    }
  }
  if (open == std::string_view::npos) return {std::string(pattern)};
  int depth = 0;
  size_t close = std::string_view::npos;
  std::vector<size_t> commas;
  for (size_t index = open; index < size; ++index) {
    const char letter = pattern[index];
    if (letter == '\\') {
      ++index;
      continue;
    }
    if (letter == '{') ++depth;
    if (letter == '}') {
      if (--depth == 0) {
        close = index;
        break;
      }
    }
    if (letter == ',' && depth == 1) commas.push_back(index);
  }
  if (close == std::string_view::npos) return {std::string(pattern)};
  const std::string_view inner = pattern.substr(open + 1, close - open - 1);
  std::vector<std::string> alternatives;
  if (!commas.empty()) {
    size_t start = open + 1;
    for (const size_t comma : commas) {
      alternatives.push_back(std::string(pattern.substr(start, comma - start)));
      start = comma + 1;
    }
    alternatives.push_back(std::string(pattern.substr(start, close - start)));
  } else {
    // Range form: {x..y} or {x..y..step} over integers or single letters.
    const size_t first = inner.find("..");
    if (first == std::string_view::npos) return {std::string(pattern)};
    const std::string_view rest = inner.substr(first + 2);
    const size_t second = rest.find("..");
    const std::string_view loText = inner.substr(0, first);
    const std::string_view hiText = second == std::string_view::npos ? rest : rest.substr(0, second);
    const std::string_view stepText = second == std::string_view::npos ? std::string_view{} : rest.substr(second + 2);
    const auto parseInt = [](std::string_view text) -> std::optional<long long> {
      if (text.empty()) return std::nullopt;
      try {
        size_t used = 0;
        const long long value = std::stoll(std::string(text), &used);
        if (used != text.size()) return std::nullopt;
        return value;
      } catch (...) {
        return std::nullopt;
      }
    };
    if (const auto lo = parseInt(loText); lo && parseInt(hiText)) {
      const long long hi = *parseInt(hiText);
      long long step = stepText.empty() ? (hi >= *lo ? 1 : -1) : parseInt(stepText).value_or(1);
      if (step == 0) step = hi >= *lo ? 1 : -1;
      const size_t width = std::max(loText.size(), hiText.size());
      for (long long value = *lo; step > 0 ? value <= hi : value >= hi; value += step) {
        std::string number = std::to_string(value);
        const bool negative = !number.empty() && number[0] == '-';
        const size_t digits = number.size() - (negative ? 1 : 0);
        if (digits < width && width > 0)
          number = (negative ? "-" : "") + std::string(width - digits, '0') + number.substr(negative ? 1 : 0);
        alternatives.push_back(number);
      }
    } else if (loText.size() == 1 && hiText.size() == 1 && stepText.empty()) {
      const int lo = static_cast<unsigned char>(loText[0]);
      const int hi = static_cast<unsigned char>(hiText[0]);
      const int step = hi >= lo ? 1 : -1;
      for (int value = lo; step > 0 ? value <= hi : value >= hi; value += step)
        alternatives.push_back(std::string(1, static_cast<char>(value)));
    } else {
      return {std::string(pattern)};
    }
    (void)inner;
  }
  std::vector<std::string> out;
  const std::string head(pattern.substr(0, open));
  const std::string tail(pattern.substr(close + 1));
  for (const std::string &alternative : alternatives) {
    for (std::string &expanded : braceExpand(alternative + tail)) out.push_back(head + expanded);
  }
  return out;
}

std::string regexEscape(char letter) {
  switch (letter) {
    case '.': case '+': case '(': case ')': case '|': case '^': case '$': case '{': case '}': case '[': case ']':
    case '\\': case '*': case '?':
      return std::string("\\") + letter;
    default:
      return std::string(1, letter);
  }
}

// Translates one path segment's glob syntax (no `/` handling) to a regex body.
std::string translateSegment(std::string_view segment) {
  std::string out;
  const size_t size = segment.size();
  size_t index = 0;
  const auto groupEnd = [&](size_t openParen) -> size_t {
    int depth = 0;
    for (size_t cursor = openParen; cursor < size; ++cursor) {
      if (segment[cursor] == '\\') {
        ++cursor;
        continue;
      }
      if (segment[cursor] == '(') ++depth;
      if (segment[cursor] == ')' && --depth == 0) return cursor;
    }
    return size - 1;
  };
  const auto translateGroup = [&](std::string_view inner) {
    std::string body;
    size_t start = 0;
    int depth = 0;
    bool firstPart = true;
    const auto flush = [&](size_t end) {
      if (!firstPart) body += "|";
      firstPart = false;
      body += translateSegment(inner.substr(start, end - start));
    };
    for (size_t cursor = 0; cursor < inner.size(); ++cursor) {
      if (inner[cursor] == '\\') {
        ++cursor;
        continue;
      }
      if (inner[cursor] == '(') ++depth;
      if (inner[cursor] == ')') --depth;
      if (inner[cursor] == '|' && depth == 0) {
        flush(cursor);
        start = cursor + 1;
      }
    }
    flush(inner.size());
    return body;
  };
  while (index < size) {
    const char letter = segment[index];
    if (letter == '\\' && index + 1 < size) {
      out += regexEscape(segment[index + 1]);
      index += 2;
      continue;
    }
    const bool extglob = index + 1 < size && segment[index + 1] == '(' &&
                         (letter == '?' || letter == '*' || letter == '+' || letter == '@' || letter == '!');
    if (extglob) {
      const size_t end = groupEnd(index + 1);
      const std::string inner = translateGroup(segment.substr(index + 2, end - index - 2));
      switch (letter) {
        case '@': out += "(?:"; out += inner; out += ")"; break;
        case '?': out += "(?:"; out += inner; out += ")?"; break;
        case '*': out += "(?:"; out += inner; out += ")*"; break;
        case '+': out += "(?:"; out += inner; out += ")+"; break;
        default: out += "(?!(?:"; out += inner; out += ")$)[^/]*"; break;
      }
      index = end + 1;
      continue;
    }
    if (letter == '*') {
      out += "[^/]*";
      ++index;
      continue;
    }
    if (letter == '?') {
      out += "[^/]";
      ++index;
      continue;
    }
    if (letter == '[') {
      size_t cursor = index + 1;
      bool negated = false;
      if (cursor < size && (segment[cursor] == '!' || segment[cursor] == '^')) {
        negated = true;
        ++cursor;
      }
      std::string body;
      if (cursor < size && segment[cursor] == ']') {
        body += "\\]";
        ++cursor;
      }
      bool closed = false;
      while (cursor < size) {
        if (segment[cursor] == ']' && cursor > index + 1) {
          closed = true;
          break;
        }
        if (segment[cursor] == '\\' && cursor + 1 < size) {
          body += regexEscape(segment[cursor + 1]);
          cursor += 2;
          continue;
        }
        if (segment[cursor] == '[' && cursor + 1 < size && segment[cursor + 1] == ':') {
          const size_t posixEnd = segment.find(":]", cursor + 2);
          if (posixEnd != std::string_view::npos) {
            const std::string_view name = segment.substr(cursor + 2, posixEnd - cursor - 2);
            if (name == "alpha") body += "A-Za-z";
            else if (name == "digit") body += "0-9";
            else if (name == "alnum") body += "A-Za-z0-9";
            else if (name == "upper") body += "A-Z";
            else if (name == "lower") body += "a-z";
            else if (name == "space") body += "\\s";
            else body += regexEscape('[') + ":";
            cursor = posixEnd + 2;
            continue;
          }
        }
        body += segment[cursor] == '[' ? "\\[" : std::string(1, segment[cursor]);
        ++cursor;
      }
      if (closed) {
        out += "[";
        out += negated ? "^" : "";
        out += body;
        out += "]";
        index = cursor + 1;
        continue;
      }
      out += "\\[";
      ++index;
      continue;
    }
    out += regexEscape(letter);
    ++index;
  }
  return out;
}

struct CompiledSegment {
  bool globstar = false;
  bool dotLiteral = false;
  std::regex regex;
};

struct Compiled {
  bool dot = true;
  std::vector<std::vector<CompiledSegment>> alternatives;
};

bool segmentMatches(const CompiledSegment &segment, std::string_view pathSegment, bool dot) {
  if (!dot && !pathSegment.empty() && pathSegment.front() == '.' && !segment.dotLiteral) return false;
  return std::regex_match(std::string(pathSegment), segment.regex);
}

bool matchSegments(const std::vector<CompiledSegment> &pattern, const std::vector<std::string> &path, bool dot,
                   size_t patternIndex, size_t pathIndex) {
  if (patternIndex == pattern.size()) return pathIndex == path.size();
  const CompiledSegment &segment = pattern[patternIndex];
  if (segment.globstar) {
    for (size_t skip = pathIndex;; ++skip) {
      if (matchSegments(pattern, path, dot, patternIndex + 1, skip)) return true;
      if (skip >= path.size()) return false;
      if (!dot && !path[skip].empty() && path[skip].front() == '.') return false;
    }
  }
  if (pathIndex >= path.size()) return false;
  if (!segmentMatches(segment, path[pathIndex], dot)) return false;
  return matchSegments(pattern, path, dot, patternIndex + 1, pathIndex + 1);
}

std::shared_ptr<const Compiled> compilePattern(std::string_view pattern, bool dot) {
  auto compiled = std::make_shared<Compiled>();
  compiled->dot = dot;
  for (const std::string &expanded : braceExpand(pattern)) {
    std::vector<CompiledSegment> segments;
    for (const std::string &segmentText : splitSegments(expanded)) {
      CompiledSegment segment;
      segment.globstar = segmentText == "**";
      segment.dotLiteral =
          !segmentText.empty() && (segmentText.front() == '.' ||
                                   (segmentText.size() > 1 && segmentText[0] == '\\' && segmentText[1] == '.'));
      if (!segment.globstar) segment.regex = std::regex("^" + translateSegment(segmentText) + "$");
      segments.push_back(std::move(segment));
    }
    compiled->alternatives.push_back(std::move(segments));
  }
  return compiled;
}

bool matchCompiled(const std::shared_ptr<const Compiled> &compiled, std::string_view filepath) {
  const std::vector<std::string> path = splitSegments(filepath);
  for (const auto &alternative : compiled->alternatives) {
    if (matchSegments(alternative, path, compiled->dot, 0, 0)) return true;
  }
  return false;
}

std::string posixPath(const std::filesystem::path &path) {
  std::string text = path.generic_string();
  return text;
}

}  // namespace

bool match(std::string_view pattern, std::string_view filepath, std::optional<bool> dot) {
  return matchCompiled(compilePattern(pattern, dot.value_or(true)), filepath);
}

std::function<bool(std::string_view)> matcher(std::string_view pattern, std::optional<bool> dot) {
  const auto compiled = compilePattern(pattern, dot.value_or(true));
  return [compiled](std::string_view filepath) { return matchCompiled(compiled, filepath); };
}

std::vector<std::string> scan(const std::string &pattern, const Options &options) {
  namespace fs = std::filesystem;
  const fs::path cwd = options.cwd ? fs::path(*options.cwd) : fs::current_path();
  std::error_code error;
  if (!fs::is_directory(cwd, error)) return {};
  const bool dot = options.dot.value_or(false);
  const bool absolutePattern = !pattern.empty() && pattern.front() == '/';
  const auto patternMatcher = matcher(pattern, dot);
  std::vector<std::string> out;
  fs::recursive_directory_iterator iterator(
      cwd, fs::directory_options::skip_permission_denied |
               (options.symlink ? fs::directory_options::follow_directory_symlink : fs::directory_options::none),
      error);
  if (error) return {};
  const fs::recursive_directory_iterator end;
  for (auto current = iterator; current != end; current.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    const fs::path &path = current->path();
    const std::string relative = posixPath(fs::relative(path, cwd, error));
    if (error) {
      error.clear();
      continue;
    }
    const bool isDirectory = current->is_directory(error);
    if (error) error.clear();
    if (isDirectory && options.include != Options::Include::all) {
      // Directories are traversed but not returned.
    } else {
      bool ignored = false;
      if (options.ignore) {
        for (const std::string &ignorePattern : *options.ignore) {
          if (match(ignorePattern, relative, dot)) {
            ignored = true;
            break;
          }
        }
      }
      if (!ignored && patternMatcher(absolutePattern ? posixPath(path) : relative)) {
        out.push_back(options.absolute ? posixPath(path) : relative);
      }
    }
    // Prune ignored directories entirely when they are ignore-matched.
    if (isDirectory && options.ignore) {
      for (const std::string &ignorePattern : *options.ignore) {
        if (match(ignorePattern, relative + "/", dot) || match(ignorePattern, relative, dot)) {
          current.disable_recursion_pending();
          break;
        }
      }
    }
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}  // namespace lazycode::util::glob
