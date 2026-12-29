#include "schema/kv.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lazycode::schema::kv {

namespace {

std::optional<Value> parseRaw(const std::string &raw) {
  try {
    return Value::parse(raw);
  } catch (const Value::exception &) {
    return std::nullopt;
  }
}

bool isNumber(const Value &value) { return value.is_number(); }

// Decodes UTF-8 into Unicode code points. Malformed bytes become U+FFFD so a
// damaged key still has a deterministic upper bound.
std::vector<char32_t> codePoints(std::string_view text) {
  std::vector<char32_t> out;
  size_t index = 0;
  while (index < text.size()) {
    const auto byte = static_cast<unsigned char>(text[index]);
    if (byte < 0x80) {
      out.push_back(static_cast<char32_t>(byte));
      ++index;
      continue;
    }
    size_t extra = 0;
    char32_t point = 0;
    if ((byte & 0xe0) == 0xc0) {
      extra = 1;
      point = byte & 0x1f;
    } else if ((byte & 0xf0) == 0xe0) {
      extra = 2;
      point = byte & 0x0f;
    } else if ((byte & 0xf8) == 0xf0) {
      extra = 3;
      point = byte & 0x07;
    } else {
      out.push_back(0xfffd);
      ++index;
      continue;
    }
    if (index + extra >= text.size()) {
      out.push_back(0xfffd);
      break;
    }
    bool valid = true;
    for (size_t offset = 1; offset <= extra; ++offset) {
      const auto next = static_cast<unsigned char>(text[index + offset]);
      if ((next & 0xc0) != 0x80) {
        valid = false;
        break;
      }
      point = (point << 6) | (next & 0x3f);
    }
    if (!valid) {
      out.push_back(0xfffd);
      ++index;
      continue;
    }
    const char32_t minimum = extra == 1 ? 0x80 : extra == 2 ? 0x800 : 0x10000;
    if (point < minimum || point > 0x10ffff || (point >= 0xd800 && point <= 0xdfff)) {
      out.push_back(0xfffd);
      index += extra + 1;
      continue;
    }
    out.push_back(point);
    index += extra + 1;
  }
  return out;
}

void appendCodePoint(std::string &out, char32_t point) {
  if (point < 0x80) {
    out.push_back(static_cast<char>(point));
  } else if (point < 0x800) {
    out.push_back(static_cast<char>(0xc0 | (point >> 6)));
    out.push_back(static_cast<char>(0x80 | (point & 0x3f)));
  } else if (point < 0x10000) {
    out.push_back(static_cast<char>(0xe0 | (point >> 12)));
    out.push_back(static_cast<char>(0x80 | ((point >> 6) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | (point & 0x3f)));
  } else {
    out.push_back(static_cast<char>(0xf0 | (point >> 18)));
    out.push_back(static_cast<char>(0x80 | ((point >> 12) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | ((point >> 6) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | (point & 0x3f)));
  }
}

int64_t normalizedLimit(std::optional<double> raw) {
  if (!raw.has_value()) return 100;
  const double value = *raw;
  if (std::isnan(value)) return 100;
  const double floored = std::floor(value);
  if (floored < 1) return 1;
  if (floored > 1000) return 1000;
  return static_cast<int64_t>(floored);
}

}  // namespace

std::optional<Value> get(const Backend &backend, const std::string &key, std::optional<Value> onInvalid) {
  const auto record = backend.get(key);
  if (!record.has_value()) return std::nullopt;
  auto parsed = parseRaw(record->raw);
  if (!parsed.has_value()) return onInvalid;
  return parsed;
}

void set(Backend &backend, const std::string &key, const Value &value, int64_t now) {
  auto existing = backend.get(key);
  Record record;
  record.key = key;
  record.raw = value.dump();
  record.timeCreated = existing.has_value() ? existing->timeCreated : now;
  record.timeUpdated = now;
  backend.put(record);
}

void remove(Backend &backend, const std::string &key) { backend.erase(key); }

std::optional<std::string> prefixEnd(std::string_view prefix) {
  const auto points = codePoints(prefix);
  for (size_t index = points.size(); index > 0; --index) {
    if (points[index - 1] < 0x10ffff) {
      std::string out;
      for (size_t before = 0; before + 1 < index; ++before) appendCodePoint(out, points[before]);
      appendCodePoint(out, points[index - 1] + 1);
      return out;
    }
  }
  return std::nullopt;
}

ScanResult scan(const Backend &backend, const ScanOptions &options) {
  const int64_t limit = normalizedLimit(options.limit);
  const auto end = prefixEnd(options.prefix);
  auto rows = backend.list();
  std::sort(rows.begin(), rows.end(), [](const Record &left, const Record &right) { return left.key < right.key; });

  std::vector<Record> matched;
  for (auto &row : rows) {
    if (!options.prefix.empty() && row.key < options.prefix) continue;
    if (end.has_value() && !(row.key < *end)) continue;
    if (options.after.has_value() && !(row.key > *options.after)) continue;
    matched.push_back(std::move(row));
    if (static_cast<int64_t>(matched.size()) > limit) break;
  }

  ScanResult result;
  const size_t take = std::min<size_t>(matched.size(), static_cast<size_t>(limit));
  for (size_t index = 0; index < take; ++index) {
    auto parsed = parseRaw(matched[index].raw);
    if (!parsed.has_value()) continue;
    result.entries.push_back(Entry{matched[index].key, std::move(*parsed)});
  }
  if (static_cast<int64_t>(matched.size()) > limit) {
    result.next = matched[static_cast<size_t>(limit - 1)].key;
  }
  return result;
}

std::vector<Entry> scanAll(const Backend &backend, const std::string &prefix, std::optional<double> limit) {
  std::vector<Entry> entries;
  std::optional<std::string> after;
  while (true) {
    ScanOptions options;
    options.prefix = prefix;
    options.after = after;
    options.limit = limit;
    auto page = scan(backend, options);
    for (auto &entry : page.entries) entries.push_back(std::move(entry));
    if (!page.next.has_value()) return entries;
    after = page.next;
  }
}

namespace lease {

LeaderLease::LeaderLease(Backend &backend, Options options) : backend_(backend), options_(std::move(options)) {}

bool LeaderLease::claim(int64_t now) {
  Value value = Value::object();
  value["owner"] = options_.owner;
  value["until"] = now + options_.ttl;

  const auto existing = backend_.get(options_.key);
  if (!existing.has_value()) {
    Record record;
    record.key = options_.key;
    record.raw = value.dump();
    record.timeCreated = now;
    record.timeUpdated = now;
    backend_.put(record);
    return true;
  }

  auto parsed = parseRaw(existing->raw);
  if (!parsed.has_value() || !parsed->is_object()) return false;
  bool claimable = false;
  const auto owner = parsed->find("owner");
  if (owner != parsed->end() && owner->is_string() && owner->get<std::string>() == options_.owner) claimable = true;
  const auto until = parsed->find("until");
  if (!claimable && until != parsed->end() && isNumber(*until) && until->get<double>() <= static_cast<double>(now)) {
    claimable = true;
  }
  if (!claimable) return false;

  Record record;
  record.key = options_.key;
  record.raw = value.dump();
  record.timeCreated = existing->timeCreated;
  record.timeUpdated = now;
  backend_.put(record);
  return true;
}

void LeaderLease::release() {
  const auto existing = backend_.get(options_.key);
  if (!existing.has_value()) return;
  auto parsed = parseRaw(existing->raw);
  if (!parsed.has_value() || !parsed->is_object()) return;
  const auto owner = parsed->find("owner");
  if (owner != parsed->end() && owner->is_string() && owner->get<std::string>() == options_.owner) {
    backend_.erase(options_.key);
  }
}

}  // namespace lease

}  // namespace lazycode::schema::kv
