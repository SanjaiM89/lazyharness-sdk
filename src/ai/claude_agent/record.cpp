#include "ai/claude_agent/record.hpp"

namespace lazycode::ai::claude_agent::sync_record {
namespace {

using lazycode::schema::Json;

}  // namespace

std::string key(const std::string &sessionID, const std::optional<std::string> &configDir) {
  if (configDir && !configDir->empty()) return "sessions/" + sessionID + ":" + *configDir;
  return "sessions/" + sessionID;
}

std::optional<Record> decode(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  if (!value.contains("claudeSessionID") || !value["claudeSessionID"].is_string()) return std::nullopt;
  Record record;
  record.claudeSessionID = value["claudeSessionID"].get<std::string>();
  if (value.contains("history")) {
    if (!value["history"].is_array()) return std::nullopt;
    for (const auto &item : value["history"]) {
      if (!item.is_object() || !item.contains("hash") || !item["hash"].is_string()) return std::nullopt;
      Checkpoint checkpoint;
      checkpoint.hash = item["hash"].get<std::string>();
      if (item.contains("claudeMessageID")) {
        if (!item["claudeMessageID"].is_string()) return std::nullopt;
        checkpoint.claudeMessageID = item["claudeMessageID"].get<std::string>();
      }
      record.history.push_back(std::move(checkpoint));
    }
  }
  if (value.contains("interrupted")) {
    if (!value["interrupted"].is_boolean()) return std::nullopt;
    record.interrupted = value["interrupted"].get<bool>();
  }
  return record;
}

Json encode(const Record &record) {
  Json value = {{"claudeSessionID", record.claudeSessionID}};
  Json history = Json::array();
  for (const auto &checkpoint : record.history) {
    Json item = {{"hash", checkpoint.hash}};
    if (checkpoint.claudeMessageID) item["claudeMessageID"] = *checkpoint.claudeMessageID;
    history.push_back(std::move(item));
  }
  value["history"] = std::move(history);
  value["interrupted"] = record.interrupted;
  return value;
}

asio::awaitable<std::optional<Record>> Store::get(const std::string &sessionID,
                                                  const std::optional<std::string> &configDir) {
  auto saved = co_await storage_->get(key(sessionID, configDir));
  if (!saved) co_return std::nullopt;
  co_return decode(*saved);
}

asio::awaitable<void> Store::set(const std::string &sessionID, const Record &record,
                                 const std::optional<std::string> &configDir) {
  co_await storage_->set(key(sessionID, configDir), encode(record));
}

asio::awaitable<void> Store::remove(const std::string &sessionID) {
  const std::string base = key(sessionID);
  co_await storage_->remove(base);
  auto folders = co_await storage_->scan(base + ":");
  for (const auto &entry : folders.entries) co_await storage_->remove(entry.key);
}

Store make(Storage &storage) { return Store(storage); }

}  // namespace lazycode::ai::claude_agent::sync_record
