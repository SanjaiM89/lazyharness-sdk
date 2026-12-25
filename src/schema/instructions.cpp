#include "schema/instructions.hpp"

#include <utility>

#include "util/canonical_json.hpp"
#include "util/hash.hpp"

namespace lazycode::util::instructions {

namespace {

std::string blockedMessage(const std::vector<Key> &keys) {
  std::string out = "Instruction initialization blocked by unavailable sources: ";
  for (size_t index = 0; index < keys.size(); ++index) {
    if (index != 0) out += ", ";
    out += keys[index];
  }
  return out;
}

std::string joinTexts(const std::vector<std::string> &parts, const char *separator) {
  std::string out;
  for (size_t index = 0; index < parts.size(); ++index) {
    if (index != 0) out += separator;
    out += parts[index];
  }
  return out;
}

}  // namespace

InitializationBlocked::InitializationBlocked(std::vector<Key> keys)
    : std::runtime_error(blockedMessage(keys)), keys(std::move(keys)) {}

DuplicateKeyError::DuplicateKeyError(Key key)
    : std::runtime_error("Duplicate instruction key: " + key), key(std::move(key)) {}

List combine(const std::vector<List> &values) {
  List sources;
  std::map<Key, bool> keys;
  for (const List &list : values) {
    for (const Source &source : list) {
      if (keys.contains(source.key)) throw DuplicateKeyError(source.key);
      keys.emplace(source.key, true);
      sources.push_back(source);
    }
  }
  return sources;
}

ReadResult read(const List &value) {
  ReadResult result;
  result.reserve(value.size());
  for (const Source &source : value) {
    result.push_back(ObservedEntry{source.key, source.read()});
  }
  return result;
}

Admission diff(const ReadResult &observed, const std::optional<Values> &previous) {
  if (!previous) {
    std::vector<Key> blocked;
    for (const ObservedEntry &entry : observed) {
      if (std::holds_alternative<Unavailable>(entry.value)) blocked.push_back(entry.key);
    }
    if (!blocked.empty()) throw InitializationBlocked(std::move(blocked));
  }

  Admission result;
  for (const ObservedEntry &entry : observed) {
    if (std::holds_alternative<Unavailable>(entry.value)) continue;
    if (std::holds_alternative<Removed>(entry.value)) {
      if (previous && previous->contains(entry.key)) {
        result.delta[entry.key] = lazycode::schema::instruction::DeltaValue{std::nullopt, true};
      }
      continue;
    }
    const Json &value = std::get<Json>(entry.value);
    const Hash next = hash(value);
    if (previous) {
      const auto before = previous->find(entry.key);
      if (before != previous->end() && before->second == next) continue;
    }
    result.delta[entry.key] = lazycode::schema::instruction::DeltaValue{std::optional<Hash>(next), false};
    result.blobs[next] = value;
  }
  return result;
}

std::vector<Rendered> renderInitial(const List &value, const std::map<Key, Json> &values) {
  std::vector<Rendered> rendered;
  for (const Source &source : value) {
    const auto stored = values.find(source.key);
    if (stored == values.end()) continue;
    const std::optional<std::string> text = source.initial(stored->second);
    if (!text) continue;
    rendered.push_back(Rendered{source.key, *text});
  }
  return rendered;
}

std::string join(const std::vector<Rendered> &rendered) {
  std::vector<std::string> parts;
  parts.reserve(rendered.size());
  for (const Rendered &part : rendered) parts.push_back(part.text);
  return joinTexts(parts, "\n\n");
}

std::string renderUpdate(const List &value, const std::map<Key, Json> &previous,
                         const std::map<Key, std::optional<Json>> &delta) {
  std::vector<std::string> parts;
  for (const Source &source : value) {
    const auto change = delta.find(source.key);
    if (change == delta.end()) continue;
    const std::optional<Json> &current = change->second;
    if (!current) {
      const auto before = previous.find(source.key);
      if (before == previous.end()) continue;
      const std::optional<std::string> text = source.removed(before->second);
      if (text) parts.push_back(*text);
      continue;
    }
    const auto before = previous.find(source.key);
    const std::optional<std::string> text = before != previous.end()
                                                ? source.changed(before->second, *current)
                                                : source.initial(*current);
    if (text) parts.push_back(*text);
  }
  return joinTexts(parts, "\n\n");
}

Hash hash(const Json &value) { return lazycode::util::hash::sha256(canonicalJson(value)); }

Values applyHashDelta(const Values &values, const lazycode::schema::instruction::Delta &delta) {
  Values result = values;
  for (const auto &[key, value] : delta) {
    if (value.removed) {
      result.erase(key);
    } else if (value.hash) {
      result[key] = *value.hash;
    }
  }
  return result;
}

}  // namespace lazycode::util::instructions
