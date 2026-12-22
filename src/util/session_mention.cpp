#include "util/session_mention.hpp"

#include "util/js_text.hpp"

namespace lazycode::util {
namespace {

constexpr std::string_view prefix = "@session:";
constexpr size_t idLength = 26;  // generated suffix after "ses_"

bool isWord(char value) {
  return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') || (value >= '0' && value <= '9') || value == '_';
}

bool isAlnum(char value) {
  return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') || (value >= '0' && value <= '9');
}

bool isSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

// (?<![\w/:@-]): the position may not follow a word character or / : @ -
bool startsAtBoundary(std::string_view text, size_t position) {
  if (position == 0) return true;
  const char before = text[position - 1];
  return !(isWord(before) || before == '/' || before == ':' || before == '@' || before == '-');
}

// (?![\w/-]): the ID may not continue into a longer token.
bool endsAtBoundary(std::string_view text, size_t position) {
  if (position >= text.size()) return true;
  const char after = text[position];
  return !(isWord(after) || after == '/' || after == '-');
}

std::string trim(std::string_view text) {
  size_t start = 0;
  size_t end = text.size();
  while (start < end && isSpace(text[start])) start++;
  while (end > start && isSpace(text[end - 1])) end--;
  return std::string(text.substr(start, end - start));
}

}  // namespace

std::vector<SessionMentionMatch> sessionMentions(std::string_view text) {
  std::vector<SessionMentionMatch> matches;
  size_t position = 0;
  while (position < text.size()) {
    const size_t found = text.find("ses_", position);
    if (found == std::string_view::npos) break;
    const size_t idEnd = found + 4 + idLength;
    bool valid = idEnd <= text.size();
    for (size_t index = found + 4; valid && index < idEnd; index++) valid = isAlnum(text[index]);
    size_t start = found;
    if (valid) {
      const bool prefixed = found >= prefix.size() && text.substr(found - prefix.size(), prefix.size()) == prefix;
      if (prefixed) start = found - prefix.size();
      valid = startsAtBoundary(text, start) && endsAtBoundary(text, idEnd);
      if (!valid && prefixed) {
        // The regex could still start the match at ses_ itself; its
        // lookbehind then sees the colon of the prefix and fails too.
        start = found;
        valid = startsAtBoundary(text, start) && endsAtBoundary(text, idEnd);
      }
    }
    if (valid) {
      matches.push_back({std::string(text.substr(found, 4 + idLength)), std::string(text.substr(start, idEnd - start)),
                         start, idEnd});
      position = idEnd;
    } else {
      position = found + 1;
    }
  }
  return matches;
}

std::optional<SessionMention> parseSessionMention(std::string_view text) {
  const auto matches = sessionMentions(text);
  if (matches.empty() || matches[0].text != text) return std::nullopt;
  return SessionMention{matches[0].id};
}

std::optional<std::string> parseSessionID(std::string_view text) {
  const std::string trimmed = trim(text);
  if (trimmed.empty()) return std::nullopt;
  const auto mention = parseSessionMention(trimmed);
  if (mention) return mention->id;
  bool hasSpace = false;
  for (const char c : trimmed) hasSpace = hasSpace || isSpace(c);
  if (jsLength(trimmed) > 20 && trimmed.starts_with("ses_") && !hasSpace) return trimmed;
  return std::nullopt;
}

std::string serializeSessionMention(const SessionMention &mention) { return std::string(prefix) + mention.id; }

}  // namespace lazycode::util
