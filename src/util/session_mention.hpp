#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util {

struct SessionMention {
  std::string id;

  bool operator==(const SessionMention &) const = default;
};

struct SessionMentionMatch {
  std::string id;
  std::string text;
  size_t start;
  size_t end;
};

// Complete generated IDs only, including while an assistant streams one.
std::vector<SessionMentionMatch> sessionMentions(std::string_view text);
std::optional<SessionMention> parseSessionMention(std::string_view text);

// Parses a direct session ID query (raw ses_... or @session:ses_...) for
// lookup inputs.
std::optional<std::string> parseSessionID(std::string_view text);

std::string serializeSessionMention(const SessionMention &mention);

}  // namespace lazycode::util
