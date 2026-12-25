#include "ai/compaction_subagents.hpp"

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/session_id.hpp"

namespace lazycode::ai::compaction_subagents {

namespace {

std::optional<std::vector<Entry>> decodeEntries(const schema::Json &value) {
  if (!value.is_array()) return std::nullopt;
  try {
    std::vector<Entry> out;
    out.reserve(value.size());
    for (const auto &item : value) {
      schema::ObjectDecoder fields(item);
      Entry entry;
      entry.id = fields.required<std::string>("id");
      if (!schema::session_id::isValid(entry.id)) fields.fail("id", "expected a ses session id");
      entry.agent = fields.optional<std::string>("agent");
      entry.title = fields.optional<std::string>("title");
      const std::string status = fields.required<std::string>("status");
      if (status != "running" && status != "idle") fields.fail("status", "expected running or idle");
      entry.status = status;
      out.push_back(std::move(entry));
    }
    return out;
  } catch (const schema::DecodeFailure &) {
    return std::nullopt;
  }
}

}  // namespace

std::string formatEntry(const Entry &entry) {
  std::string details;
  if (entry.agent && !entry.agent->empty()) details = *entry.agent;
  if (!details.empty()) details += ", ";
  details += entry.status;
  std::string head = "- " + entry.id + " (" + details + ")";
  if (entry.title && !entry.title->empty()) return head + ": " + *entry.title;
  return head;
}

std::string format(const schema::session_message::CompactionCompleted &message) {
  if (!message.base.metadata) return {};
  const auto found = message.base.metadata->find("subagents");
  if (found == message.base.metadata->end()) return {};
  const auto entries = decodeEntries(found->second);
  if (!entries || entries->empty()) return {};

  std::string out = "<subagents>";
  for (const auto &entry : *entries) out += "\n" + formatEntry(entry);
  out += "\n</subagents>";
  return out;
}

}  // namespace lazycode::ai::compaction_subagents
