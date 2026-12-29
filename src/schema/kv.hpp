#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::kv {

using Value = Json;

struct Entry {
  std::string key;
  Value value;

  bool operator==(const Entry &) const = default;
};

struct ScanOptions {
  std::string prefix;
  std::optional<std::string> after;
  std::optional<double> limit;
};

struct ScanResult {
  std::vector<Entry> entries;
  std::optional<std::string> next;
};

// One stored row. `raw` is the stored JSON text, which may be damaged; KV
// keeps damaged rows intact and reports them as misses instead of deleting or
// replacing them.
struct Record {
  std::string key;
  std::string raw;
  int64_t timeCreated = 0;
  int64_t timeUpdated = 0;
};

// The KV table operations the helper needs. A database-backed runtime fills
// these in with the corresponding SQL statements.
struct Backend {
  std::function<std::optional<Record>(const std::string &)> get;
  std::function<void(const Record &)> put;
  std::function<void(const std::string &)> erase;
  std::function<std::vector<Record>()> list;
};

// Reads one JSON value. An absent key yields nothing; damaged JSON yields
// `onInvalid` when the caller supplied one, otherwise nothing.
std::optional<Value> get(const Backend &backend, const std::string &key,
                         std::optional<Value> onInvalid = std::nullopt);

void set(Backend &backend, const std::string &key, const Value &value, int64_t now);
void remove(Backend &backend, const std::string &key);

// The key that sorts immediately after every key under `prefix`, or nothing
// when no such bound exists. Follows Unicode code points like the upstream
// string algorithm.
std::optional<std::string> prefixEnd(std::string_view prefix);

// Pages through keys under `prefix` in ascending key order. Damaged rows are
// skipped but still consume page slots and can be returned as the next cursor.
ScanResult scan(const Backend &backend, const ScanOptions &options);

// Every entry under `prefix`, following `scan` pages in key order.
std::vector<Entry> scanAll(const Backend &backend, const std::string &prefix,
                           std::optional<double> limit = std::nullopt);

namespace lease {

struct Options {
  // The KV key the lease lives at.
  std::string key;
  // Names this holder: only it may claim a lease it holds, and only it may
  // give one up.
  std::string owner;
  // How long a claim holds without a heartbeat, in milliseconds.
  int64_t ttl = 0;
};

// A leader lease stored at a KV key as `{"owner": ..., "until": ...}`.
class LeaderLease {
 public:
  LeaderLease(Backend &backend, Options options);

  // Takes the lease when it is free, expired or already ours.
  bool claim(int64_t now);

  // Gives the lease up only while it is ours.
  void release();

 private:
  Backend &backend_;
  Options options_;
};

}  // namespace lease

}  // namespace lazycode::schema::kv
