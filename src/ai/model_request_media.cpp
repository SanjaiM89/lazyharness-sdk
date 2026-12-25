#include "ai/model_request_media.hpp"

#include <functional>
#include <limits>
#include <type_traits>
#include <utility>

#include "ai/schema/tools.hpp"
#include "util/mime.hpp"

namespace lazycode::ai::model_request_media {
namespace {

using schema::AssistantMessage;
using schema::AssistantPart;
using schema::MediaPart;
using schema::Message;
using schema::SystemMessage;
using schema::TextPart;
using schema::ToolMessage;
using schema::ToolResultContent;
using schema::ToolResultPart;
using schema::UserMessage;

using media_limit::MediaKind;

constexpr std::int64_t IMAGE_BYTES_TRIGGER = 25 * 1024 * 1024;
constexpr std::int64_t IMAGE_BYTES_TARGET = 15 * 1024 * 1024;
constexpr std::int64_t AUDIO_VIDEO_BYTES_TRIGGER = 60 * 1024 * 1024;
constexpr std::int64_t AUDIO_VIDEO_BYTES_TARGET = 30 * 1024 * 1024;
constexpr std::int64_t AUDIO_VIDEO_COUNT_TRIGGER = 4;
constexpr std::int64_t AUDIO_VIDEO_COUNT_TARGET = 2;
constexpr std::string_view IMAGE_REMOVED =
    "[This image was removed to reduce the request size and is no longer visible. Do not make claims about its "
    "contents from memory. If needed, retrieve it again with an available tool or ask the user to attach it again.]";

std::optional<MediaKind> mimeToModality(std::string_view mime) {
  if (mime.starts_with("image/")) return MediaKind::image;
  if (mime.starts_with("audio/")) return MediaKind::audio;
  if (mime.starts_with("video/")) return MediaKind::video;
  if (mime == "application/pdf") return MediaKind::pdf;
  return std::nullopt;
}

std::optional<MediaKind> mediaKind(const std::string &mime) {
  return mimeToModality(::lazycode::util::mime::essence(mime));
}

std::string removedNote(const std::string &mime, const std::optional<std::string> &name) {
  const auto kind = mediaKind(mime);
  if (kind == MediaKind::image) return std::string(IMAGE_REMOVED);
  std::string label;
  if (kind == MediaKind::pdf) {
    label = "PDF";
  } else if (kind) {
    label = std::string(media_limit::toString(*kind));
  } else {
    label = "attachment";
  }
  return "[This " + label +
         " was removed to reduce the request size and is no longer available. Do not make claims about its contents "
         "from memory. If needed, read " +
         name.value_or("the file") + " again or ask the user to attach it again.]";
}

template <class Fn>
void forEachMedia(const std::vector<Message> &messages, Fn &&visit) {
  auto visitToolResult = [&](const ToolResultPart &part) {
    const auto *content = std::get_if<ToolResultContent>(&part.result);
    if (!content) return;
    for (const auto &item : content->value) {
      if (const auto *file = std::get_if<::lazycode::schema::tool::FileContent>(&item)) {
        const std::int64_t size =
            file->uri.starts_with("data:") ? static_cast<std::int64_t>(file->uri.size()) : 0;
        visit(file->mime, size);
      }
    }
  };
  for (const auto &message : messages) {
    std::visit(
        [&](const auto &item) {
          using T = std::decay_t<decltype(item)>;
          if constexpr (std::is_same_v<T, UserMessage>) {
            for (const auto &part : item.content) {
              if (const auto *mediaPart = std::get_if<MediaPart>(&part)) {
                visit(mediaPart->media.mediaType, mediaBytes(mediaPart->media));
              }
            }
          } else if constexpr (std::is_same_v<T, AssistantMessage>) {
            for (const auto &part : item.content) {
              if (const auto *mediaPart = std::get_if<MediaPart>(&part)) {
                visit(mediaPart->media.mediaType, mediaBytes(mediaPart->media));
              } else if (const auto *toolResult = std::get_if<ToolResultPart>(&part)) {
                visitToolResult(*toolResult);
              }
            }
          } else if constexpr (std::is_same_v<T, ToolMessage>) {
            for (const auto &part : item.content) visitToolResult(part);
          }
        },
        message);
  }
}

using ReplaceText = std::function<std::optional<std::string>(const std::string &mime,
                                                              const std::optional<std::string> &name)>;

std::vector<Message> replaceMediaText(const std::vector<Message> &messages, const ReplaceText &replace) {
  auto replaceToolResult = [&](const ToolResultPart &part) -> ToolResultPart {
    const auto *content = std::get_if<ToolResultContent>(&part.result);
    if (!content) return part;
    auto value = content->value;
    bool changed = false;
    for (auto &item : value) {
      if (const auto *file = std::get_if<::lazycode::schema::tool::FileContent>(&item)) {
        const auto text = replace(file->mime, file->name);
        if (!text) continue;
        item = ::lazycode::schema::tool::TextContent{*text};
        changed = true;
      }
    }
    if (!changed) return part;
    ToolResultPart out = part;
    ToolResultContent result = *content;
    result.value = std::move(value);
    out.result = std::move(result);
    return out;
  };

  std::vector<Message> out;
  out.reserve(messages.size());
  for (const auto &message : messages) {
    Message next = message;
    std::visit(
        [&](auto &item) {
          using T = std::decay_t<decltype(item)>;
          if constexpr (std::is_same_v<T, UserMessage>) {
            bool changed = false;
            for (auto &part : item.content) {
              if (const auto *mediaPart = std::get_if<MediaPart>(&part)) {
                const auto text = replace(mediaPart->media.mediaType, mediaPart->filename);
                if (!text) continue;
                part = TextPart{*text, std::nullopt, std::nullopt};
                changed = true;
              }
            }
            (void)changed;
          } else if constexpr (std::is_same_v<T, AssistantMessage>) {
            for (auto &part : item.content) {
              if (const auto *mediaPart = std::get_if<MediaPart>(&part)) {
                const auto text = replace(mediaPart->media.mediaType, mediaPart->filename);
                if (text) part = TextPart{*text, std::nullopt, std::nullopt};
              } else if (const auto *toolResult = std::get_if<ToolResultPart>(&part)) {
                const auto updated = replaceToolResult(*toolResult);
                part = updated;
              }
            }
          } else if constexpr (std::is_same_v<T, ToolMessage>) {
            for (auto &part : item.content) part = replaceToolResult(part);
          }
        },
        next);
    out.push_back(std::move(next));
  }
  return out;
}

struct Budget {
  std::int64_t bytes = std::numeric_limits<std::int64_t>::max();
  std::optional<std::int64_t> count;
};

std::vector<Message> bound(const std::vector<Message> &messages, const std::function<bool(const std::string &)> &matches,
                           const Budget &trigger, const Budget &target) {
  std::vector<std::int64_t> sizes;
  forEachMedia(messages, [&](const std::string &mime, std::int64_t size) {
    if (matches(mime)) sizes.push_back(size);
  });
  if (sizes.empty()) return messages;
  // Replay the media in order, dropping the oldest down to the target whenever
  // the kept payload passes the trigger.
  std::size_t cut = 0;
  std::int64_t kept = 0;
  const std::int64_t triggerCount = trigger.count.value_or(std::numeric_limits<std::int64_t>::max());
  const std::int64_t targetCount = target.count.value_or(std::numeric_limits<std::int64_t>::max());
  for (std::size_t index = 0; index < sizes.size(); ++index) {
    kept += sizes[index];
    const std::int64_t count = static_cast<std::int64_t>(index + 1 - cut);
    if (kept <= trigger.bytes && count <= triggerCount) continue;
    while (kept > target.bytes || static_cast<std::int64_t>(index + 1 - cut) > targetCount) {
      kept -= sizes[cut++];
    }
  }
  if (cut == 0) return messages;

  std::size_t index = 0;
  return replaceMediaText(messages, [&](const std::string &mime, const std::optional<std::string> &name)
                                         -> std::optional<std::string> {
    if (!matches(mime)) return std::nullopt;
    const std::size_t position = index++;
    if (position >= cut) return std::nullopt;
    // Remote media in the trimmed prefix only helps satisfy a count limit.
    if (!trigger.count && sizes[position] == 0) return std::nullopt;
    return removedNote(mime, name);
  });
}

std::vector<Message> boundMediaImpl(const std::vector<Message> &messages,
                                    const media_limit::Bounds *overrides) {
  const Budget infinite{};
  auto makeMatcher = [](auto predicate) {
    return [predicate](const std::string &mime) {
      const auto kind = mediaKind(mime);
      return kind && predicate(*kind);
    };
  };
  auto base = bound(messages, makeMatcher([](MediaKind kind) { return kind == MediaKind::image; }),
                   Budget{IMAGE_BYTES_TRIGGER}, Budget{IMAGE_BYTES_TARGET});
  base = bound(base,
               makeMatcher([](MediaKind kind) { return kind == MediaKind::audio || kind == MediaKind::video; }),
               Budget{AUDIO_VIDEO_BYTES_TRIGGER, AUDIO_VIDEO_COUNT_TRIGGER},
               Budget{AUDIO_VIDEO_BYTES_TARGET, AUDIO_VIDEO_COUNT_TARGET});
  if (!overrides) return base;
  auto current = std::move(base);
  if (overrides->counts) {
    for (const MediaKind kind : media_limit::KINDS) {
      const auto found = overrides->counts->find(kind);
      if (found == overrides->counts->end()) continue;
      const auto cap = found->second;
      current = bound(current, makeMatcher([kind](MediaKind candidate) { return candidate == kind; }),
                      Budget{infinite.bytes, cap.trigger}, Budget{infinite.bytes, cap.target});
    }
  }
  if (overrides->totalBytes) {
    const auto total = *overrides->totalBytes;
    current = bound(current, makeMatcher([](MediaKind) { return true; }), Budget{total.trigger},
                    Budget{total.target});
  }
  return current;
}

}  // namespace

std::int64_t mediaBytes(const media::Asset &asset) {
  if (const auto *base64 = std::get_if<media::Base64Source>(&asset.source)) {
    return static_cast<std::int64_t>(base64->data.size());
  }
  if (const auto *bytes = std::get_if<media::BytesSource>(&asset.source)) {
    return static_cast<std::int64_t>((bytes->data.size() + 2) / 3) * 4;
  }
  return 0;
}

Measure measureMedia(const std::vector<Message> &messages) {
  Measure out;
  forEachMedia(messages, [&](const std::string &mime, std::int64_t size) {
    const auto kind = mediaKind(mime);
    if (!kind) return;
    out.counts[*kind] += 1;
    out.bytes += size;
  });
  return out;
}

std::vector<Message> boundMedia(const std::vector<Message> &messages, const media_limit::Bounds &overrides) {
  return boundMediaImpl(messages, &overrides);
}

std::vector<Message> boundMedia(const std::vector<Message> &messages) { return boundMediaImpl(messages, nullptr); }

}  // namespace lazycode::ai::model_request_media
