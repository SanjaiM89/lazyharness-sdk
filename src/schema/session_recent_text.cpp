#include "schema/session_recent_text.hpp"

#include <type_traits>

#include "util/js_text.hpp"

namespace lazycode::schema::session_recent_text {
namespace {

constexpr size_t TOOL_OUTPUT_MAX_CHARS = 1250;

std::string joinLines(const std::vector<std::string> &lines) {
  std::string out;
  for (const auto &line : lines) {
    if (!out.empty()) out += "\n";
    out += line;
  }
  return out;
}

std::string attachmentLine(std::string_view mime, const prompt::FileSource &source,
                           const std::optional<std::string> &name) {
  std::string display;
  if (name) {
    display = *name;
  } else if (const auto *uri = std::get_if<prompt::UriSource>(&source)) {
    display = uri->uri;
  } else {
    display = "inline attachment";
  }
  return "[Attached " + std::string(mime) + ": " + display + "]";
}

std::string userText(const std::string &text, const std::optional<std::vector<prompt::SkillAttachment>> &skills,
                     const std::optional<std::vector<session_stored::File>> &files) {
  std::vector<std::string> lines;
  if (skills) {
    for (const auto &skill : *skills) {
      if (!skill.text) continue;
      lines.push_back("[Skill activated: " + skill.name + "]\n" + *skill.text);
    }
  }
  lines.push_back("[User]: " + text);
  if (files) {
    for (const auto &file : *files) {
      std::visit(
          [&](const auto &item) {
            lines.push_back(attachmentLine(item.mime, item.source, item.name));
          },
          file);
    }
  }
  return joinLines(lines);
}

std::string toolCallInput(const session_message::ToolState &state) {
  return std::visit(
      [](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, session_message::ToolStateStreaming>) {
          return item.input;
        } else {
          return encodeValue(item.input).dump();
        }
      },
      state);
}

std::string assistantText(const session_message::Assistant &message) {
  std::vector<std::string> lines;
  for (const auto &part : message.content) {
    std::visit(
        [&](const auto &item) {
          using T = std::decay_t<decltype(item)>;
          if constexpr (std::is_same_v<T, session_message::AssistantText>) {
            lines.push_back("[Assistant]: " + item.text);
          } else if constexpr (std::is_same_v<T, session_message::AssistantReasoning>) {
            return;
          } else {
            const std::string call =
                "[Assistant tool call]: " + item.name + "(" + toolCallInput(item.state) + ")";
            lines.push_back(call);
            std::visit(
                [&](const auto &state) {
                  using S = std::decay_t<decltype(state)>;
                  if constexpr (std::is_same_v<S, session_message::ToolStateCompleted>) {
                    lines.push_back("[Tool result]: " +
                                    truncateToolOutput(serializeToolContent(state.content)));
                  } else if constexpr (std::is_same_v<S, session_message::ToolStateError>) {
                    lines.push_back("[Tool error]: " + state.error.message);
                  }
                },
                item.state);
          }
        },
        part);
  }
  return joinLines(lines);
}

bool backgroundShell(const session_message::Base &base) {
  if (!base.metadata) return false;
  const auto found = base.metadata->find("background");
  return found != base.metadata->end() && found->second.is_boolean() &&
         found->second.get<bool>();
}

}  // namespace

std::string kept(const session_message::CompactionCompleted &message) {
  if (!message.base.metadata) return {};
  const auto found = message.base.metadata->find("recent");
  if (found == message.base.metadata->end() || !found->second.is_string()) return {};
  return found->second.get<std::string>();
}

std::string truncateToolOutput(std::string_view value) {
  if (util::jsLength(value) <= TOOL_OUTPUT_MAX_CHARS) return std::string(value);

  // Count code points so a surrogate pair is never split.
  const std::u16string units = util::utf8ToUtf16(value);
  size_t end = 0;
  size_t keep = 0;
  while (end < units.size()) {
    if (keep == TOOL_OUTPUT_MAX_CHARS) break;
    const char16_t unit = units[end];
    size_t width = 1;
    if (unit >= 0xd800 && unit <= 0xdbff && end + 1 < units.size() && units[end + 1] >= 0xdc00 &&
        units[end + 1] <= 0xdfff) {
      width = 2;
    }
    end += width;
    keep++;
  }
  if (end == units.size()) return std::string(value);
  return util::utf16ToUtf8(std::u16string_view(units).substr(0, end)) + "\n[truncated]";
}

std::string serializeToolContent(const std::vector<tool::Content> &content) {
  std::vector<std::string> lines;
  lines.reserve(content.size());
  for (const auto &item : content) {
    std::visit(
        [&](const auto &part) {
          using T = std::decay_t<decltype(part)>;
          if constexpr (std::is_same_v<T, tool::TextContent>) {
            lines.push_back(part.text);
          } else {
            lines.push_back("[Attached " + part.mime + (part.name ? ": " + *part.name : "") + "]");
          }
        },
        item);
  }
  return joinLines(lines);
}

std::string messageToText(const session_message::Info &message) {
  return std::visit(
      [](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, session_message::User>) {
          std::vector<std::string> lines;
          if (item.prompt.skills) {
            for (const auto &skill : *item.prompt.skills) {
              if (!skill.text) continue;
              lines.push_back("[Skill activated: " + skill.name + "]\n" + *skill.text);
            }
          }
          lines.push_back("[User]: " + item.prompt.text);
          if (item.prompt.files) {
            for (const auto &file : *item.prompt.files) {
              lines.push_back(attachmentLine(file.mime, file.source, file.name));
            }
          }
          return joinLines(lines);
        } else if constexpr (std::is_same_v<T, session_message::LocationSwitched>) {
          return "[User]: The working directory has been changed to " + item.location.directory + ".";
        } else if constexpr (std::is_same_v<T, session_message::Assistant>) {
          return assistantText(item);
        } else if constexpr (std::is_same_v<T, session_message::Synthetic>) {
          return "[Synthetic context]: " + item.text;
        } else if constexpr (std::is_same_v<T, session_message::Skill>) {
          return "[Skill activated: " + item.name + "]\n" + item.text;
        } else if constexpr (std::is_same_v<T, session_message::Shell>) {
          if (backgroundShell(item.base)) return {};
          const std::string output = item.output ? item.output->output : std::string{};
          return "[Shell]: " + item.command + "\n" + truncateToolOutput(output);
        } else {
          return {};
        }
      },
      message);
}

std::string messageToText(const session_stored::User &message) {
  return userText(message.text, message.skills, message.files);
}

}  // namespace lazycode::schema::session_recent_text
