#pragma once

#include <asio.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::sync_record {

struct Checkpoint {
  std::string hash;
  std::optional<std::string> claudeMessageID;

  bool operator==(const Checkpoint &) const = default;
};

// One Claude Agent session's bridge state. History is absent when there is no
// saved run to reconcile; interrupted marks a cancelled reply owned by Claude.
struct Record {
  std::string claudeSessionID;
  std::vector<Checkpoint> history;
  bool interrupted = false;

  bool operator==(const Record &) const = default;
};

struct StorageEntry {
  std::string key;

  bool operator==(const StorageEntry &) const = default;
};

struct ScanResult {
  std::vector<StorageEntry> entries;
};

// The storage operations the record needs. Missing keys read as no value.
class Storage {
 public:
  virtual ~Storage() = default;

  virtual asio::awaitable<std::optional<lazycode::schema::Json>> get(const std::string &key) = 0;
  virtual asio::awaitable<void> set(const std::string &key, const lazycode::schema::Json &value) = 0;
  virtual asio::awaitable<void> remove(const std::string &key) = 0;
  virtual asio::awaitable<ScanResult> scan(const std::string &prefix) = 0;
};

// Each Claude config folder has its own transcripts, so a chat keeps one
// record per folder.
std::string key(const std::string &sessionID,
                const std::optional<std::string> &configDir = std::nullopt);

// Decodes a stored value, returning no record for an invalid shape.
std::optional<Record> decode(const lazycode::schema::Json &value);
lazycode::schema::Json encode(const Record &record);

class Store {
 public:
  explicit Store(Storage &storage) : storage_(&storage) {}

  asio::awaitable<std::optional<Record>> get(const std::string &sessionID,
                                             const std::optional<std::string> &configDir = std::nullopt);
  asio::awaitable<void> set(const std::string &sessionID, const Record &record,
                            const std::optional<std::string> &configDir = std::nullopt);
  asio::awaitable<void> remove(const std::string &sessionID);

 private:
  Storage *storage_;
};

Store make(Storage &storage);

}  // namespace lazycode::ai::claude_agent::sync_record
