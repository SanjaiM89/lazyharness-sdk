#include "ai/subagent_completion.hpp"

#include <algorithm>
#include <string_view>

#include "util/background_result.hpp"
#include "util/js_text.hpp"

namespace lazycode::ai::subagent_completion {
namespace {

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

std::u16string cleanedUtf16(const std::string &value) {
  const std::u16string input = util::utf8ToUtf16(value);
  std::u16string out;
  out.reserve(input.size());
  bool pendingSpace = false;
  for (char16_t code : input) {
    if (isJsWhitespace(code)) {
      if (!out.empty()) pendingSpace = true;
      continue;
    }
    if (pendingSpace) {
      out.push_back(u' ');
      pendingSpace = false;
    }
    out.push_back(code);
  }
  return out;
}

const char *STILL_RUNNING = "\n\nBackground work still running:\n";

}  // namespace

std::string text(const schema::session_message::Info *message) {
  if (message == nullptr || !std::holds_alternative<schema::session_message::Assistant>(*message)) return NO_TEXT;
  return texts({*message});
}

std::string text(const std::optional<schema::session_message::Info> &message) {
  if (!message) return NO_TEXT;
  return text(&*message);
}

std::string texts(const std::vector<schema::session_message::Info> &messages) {
  std::string out;
  bool first = true;
  for (const auto &message : messages) {
    const auto *assistant = std::get_if<schema::session_message::Assistant>(&message);
    if (assistant == nullptr) continue;
    for (const auto &part : assistant->content) {
      const auto *textPart = std::get_if<schema::session_message::AssistantText>(&part);
      if (textPart == nullptr || textPart->text.empty()) continue;
      if (!first) out += "\n\n";
      first = false;
      out += textPart->text;
    }
  }
  return out.empty() ? NO_TEXT : out;
}

std::string clean(const std::string &value) { return util::utf16ToUtf8(cleanedUtf16(value)); }

std::string truncate(const std::string &value, int64_t max) {
  std::vector<std::u16string> codePoints;
  const std::u16string input = util::utf8ToUtf16(value);
  for (size_t index = 0; index < input.size(); index++) {
    const char16_t code = input[index];
    if (code >= 0xd800 && code <= 0xdbff && index + 1 < input.size() && input[index + 1] >= 0xdc00 &&
        input[index + 1] <= 0xdfff) {
      codePoints.push_back(input.substr(index, 2));
      index++;
    } else {
      codePoints.push_back(input.substr(index, 1));
    }
  }
  if (static_cast<int64_t>(codePoints.size()) <= max) return value;
  // Array.prototype.slice(0, max - 1) semantics for negative ends.
  int64_t end = max - 1;
  if (end < 0) end = std::max<int64_t>(static_cast<int64_t>(codePoints.size()) + end, 0);
  end = std::min(end, static_cast<int64_t>(codePoints.size()));
  std::u16string out;
  for (int64_t index = 0; index < end; index++) out += codePoints[static_cast<size_t>(index)];
  out.push_back(0x2026);
  return util::utf16ToUtf8(out);
}

std::string line(const RunningBackgroundItem &item, const std::string &owner) {
  const std::string sessionID = std::visit([](const auto &value) { return value.sessionID; }, item);
  const std::string location = sessionID != owner ? ", in " + sessionID : "";
  if (const auto *value = std::get_if<RunningCodeMode>(&item))
    return "- Code Mode script (" + value->jobID + location + ")";
  if (const auto *value = std::get_if<RunningShell>(&item))
    return "- shell (" + value->shellID + location + "): " + clean(value->command);
  if (const auto *value = std::get_if<RunningImage>(&item))
    return "- image (" + value->model + location + "): " + value->path;
  if (const auto *value = std::get_if<RunningVideo>(&item))
    return "- video (" + value->path + location + ")";
  const auto &value = std::get<RunningSubagent>(item);
  return "- subagent (" + value.agent + ", sessionID: " + value.childSessionID + "): " + clean(value.description);
}

std::string formatBody(const std::string &body, const std::string &childSessionID,
                       const std::optional<std::vector<RunningBackgroundItem>> &background) {
  if (!background || background->empty()) return body;
  std::string out = body;
  out += STILL_RUNNING;
  bool first = true;
  for (const auto &item : *background) {
    if (!first) out += "\n";
    first = false;
    out += line(item, childSessionID);
  }
  return out;
}

Delivery deliver(const DeliverInput &input, const DeliverOptions &options) {
  Delivery result;
  if (input.status == schema::job::Status::running) return result;
  const auto &recovery = input.recovery;
  std::string body;
  if (input.status == schema::job::Status::completed) {
    body = input.output ? *input.output : NO_TEXT;
  } else if (input.status == schema::job::Status::error) {
    body = input.error ? *input.error : "Subagent failed";
  } else {
    if (input.output) {
      body = *input.output;
    } else if (input.error) {
      body = *input.error;
    } else {
      body = "Subagent cancelled";
    }
  }
  std::optional<std::vector<RunningBackgroundItem>> outstanding;
  if (options.join) {
    outstanding = std::vector<RunningBackgroundItem>{};
  } else {
    outstanding = recovery.outstanding;
  }
  const bool hasOutstanding = outstanding.has_value() && !outstanding->empty();
  const std::string state = input.status == schema::job::Status::completed && hasOutstanding
                                ? "running"
                                : std::string(schema::job::toString(input.status));
  const std::string formatted = formatBody(body, recovery.childSessionID, outstanding);

  SyntheticInput synthetic;
  if (input.notificationID && !input.notificationID->empty()) synthetic.id = input.notificationID;
  synthetic.sessionID = recovery.parentSessionID;
  synthetic.description = recovery.description;
  synthetic.text = util::background_result::render(
      "kind=\"subagent\" sessionID=\"" + recovery.childSessionID + "\" state=\"" + state + "\" description=\"" +
          recovery.description + "\"",
      formatted);
  schema::session_message::Metadata metadata;
  metadata["source"] = "subagent";
  metadata["childID"] = recovery.childSessionID;
  metadata["agent"] = recovery.agent;
  metadata["state"] = std::string(schema::job::toString(input.status));
  synthetic.metadata = std::move(metadata);
  result.synthetic = std::move(synthetic);
  if (input.notificationID && !input.notificationID->empty()) result.completedBackground = input.notificationID;
  return result;
}

}  // namespace lazycode::ai::subagent_completion
