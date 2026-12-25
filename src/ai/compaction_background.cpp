#include "ai/compaction_background.hpp"

#include <string>
#include <type_traits>
#include <variant>

#include "ai/subagent_completion.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::compaction_background {

namespace jr = schema::job_recovery;
using jr::Image;
using jr::OutstandingItem;
using jr::Recovery;
using jr::Shell;
using jr::Video;

namespace {

subagent_completion::RunningBackgroundItem runningItem(const OutstandingItem &item) {
  return std::visit(
      [](const auto &value) -> subagent_completion::RunningBackgroundItem {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, Shell>) {
          return subagent_completion::RunningShell{value.sessionID, value.shellID, value.command};
        } else if constexpr (std::is_same_v<T, Image>) {
          return subagent_completion::RunningImage{value.sessionID, value.path, value.model};
        } else if constexpr (std::is_same_v<T, Video>) {
          return subagent_completion::RunningVideo{value.sessionID, value.path};
        } else if constexpr (std::is_same_v<T, jr::CodeMode>) {
          return subagent_completion::RunningCodeMode{value.sessionID, value.jobID};
        } else {
          return subagent_completion::RunningSubagent{value.sessionID, value.childSessionID, value.agent,
                                                      value.description};
        }
      },
      item);
}

std::string itemSessionID(const OutstandingItem &item) {
  return std::visit([](const auto &value) { return value.sessionID; }, item);
}

}  // namespace

std::vector<OutstandingItem> collect(const std::vector<Recovery> &running, const std::string &sessionID) {
  std::vector<OutstandingItem> out;
  for (const auto &recovery : running) {
    if (out.size() >= MAX) break;
    std::visit(
        [&](const auto &value) {
          using T = std::decay_t<decltype(value)>;
          if constexpr (std::is_same_v<T, jr::SubagentRecovery>) {
            return;
          } else if (value.sessionID != sessionID) {
            return;
          } else if constexpr (std::is_same_v<T, Shell>) {
            out.push_back(OutstandingItem(Shell{
                value.sessionID,
                value.shellID,
                subagent_completion::truncate(subagent_completion::clean(value.command), MAX_COMMAND_CHARS),
                value.persistent,
            }));
          } else if constexpr (std::is_same_v<T, jr::VideoRecovery>) {
            out.push_back(OutstandingItem(Video{value.sessionID, value.path}));
          } else if constexpr (std::is_same_v<T, Image>) {
            out.push_back(OutstandingItem(value));
          } else {
            out.push_back(OutstandingItem(value));
          }
        },
        recovery);
  }
  return out;
}

std::string format(const schema::session_message::CompactionCompleted &message) {
  if (!message.base.metadata) return {};
  const auto found = message.base.metadata->find("background");
  if (found == message.base.metadata->end()) return {};
  const auto decoded = schema::decode<std::vector<OutstandingItem>>(found->second);
  if (!decoded) return {};
  const auto &items = decoded.value();
  if (items.empty()) return {};

  std::string out = "<background-work>";
  for (const auto &item : items) {
    out += "\n";
    out += subagent_completion::line(runningItem(item), itemSessionID(item));
  }
  out += "\n</background-work>";
  return out;
}

}  // namespace lazycode::ai::compaction_background
