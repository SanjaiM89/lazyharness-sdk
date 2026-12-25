#include "util/client_usage.hpp"

#include <variant>

namespace lazycode::util::client_usage {
namespace {

const std::string *messageID(const schema::session_message::Info &message) {
  return std::visit(
      [](const auto &value) -> const std::string * {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, schema::session_message::Compaction>) {
          return std::visit([](const auto &inner) -> const std::string * { return &inner.base.id; }, value);
        } else {
          return &value.base.id;
        }
      },
      message);
}

bool completedCompaction(const schema::session_message::Info &message) {
  const auto *compaction = std::get_if<schema::session_message::Compaction>(&message);
  if (!compaction) return false;
  return std::holds_alternative<schema::session_message::CompactionCompleted>(*compaction);
}

}  // namespace

const schema::session_message::Assistant *lastAssistantWithUsage(
    const std::vector<schema::session_message::Info> &messages,
    const std::optional<std::string> &boundary) {
  std::ptrdiff_t boundaryIndex = -1;
  if (boundary) {
    for (std::size_t index = 0; index < messages.size(); ++index) {
      const std::string *id = messageID(messages[index]);
      if (id && *id == *boundary) {
        boundaryIndex = static_cast<std::ptrdiff_t>(index);
        break;
      }
    }
    if (boundaryIndex == -1) return nullptr;
  }
  const std::size_t end = boundaryIndex == -1 ? messages.size() : static_cast<std::size_t>(boundaryIndex);

  std::ptrdiff_t compactionIndex = -1;
  for (std::size_t index = 0; index < end; ++index) {
    if (completedCompaction(messages[index])) compactionIndex = static_cast<std::ptrdiff_t>(index);
  }

  for (std::size_t index = end; index > 0; --index) {
    const std::size_t at = index - 1;
    if (static_cast<std::ptrdiff_t>(at) <= compactionIndex) break;
    const auto *assistant = std::get_if<schema::session_message::Assistant>(&messages[at]);
    if (assistant && assistant->tokens.has_value()) return assistant;
  }
  return nullptr;
}

}  // namespace lazycode::util::client_usage
