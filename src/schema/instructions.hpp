#pragma once

#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/instruction.hpp"

namespace lazycode::util::instructions {

using Key = std::string;
using Hash = std::string;
using Json = lazycode::schema::Json;

struct Unavailable {
  bool operator==(const Unavailable &) const = default;
};

struct Removed {
  bool operator==(const Removed &) const = default;
};

inline constexpr Unavailable unavailable{};
inline constexpr Removed removed{};

template <class A>
using ReadValue = std::variant<A, Unavailable, Removed>;

using Observation = ReadValue<Json>;
using Values = std::map<Key, Hash>;

class InitializationBlocked : public std::runtime_error {
 public:
  explicit InitializationBlocked(std::vector<Key> keys);

  std::vector<Key> keys;
};

class DuplicateKeyError : public std::runtime_error {
 public:
  explicit DuplicateKeyError(Key key);

  Key key;
};

// One composable instruction source over canonical JSON.
struct Source {
  Key key;
  std::function<Observation()> read;
  std::function<std::optional<std::string>(const Json &)> initial;
  std::function<std::optional<std::string>(const Json &, const Json &)> changed;
  std::function<std::optional<std::string>(const Json &)> removed;
};

using List = std::vector<Source>;

template <class A>
struct Definition {
  Key key;
  std::function<ReadValue<A>()> read;
  std::function<std::string(const A &)> initial;
  std::function<std::optional<std::string>(const A &, const A &)> changed;
  std::optional<std::function<std::optional<std::string>(const A &)>> removed;
};

struct ObservedEntry {
  Key key;
  Observation value;
};

using ReadResult = std::vector<ObservedEntry>;

struct Admission {
  lazycode::schema::instruction::Delta delta;
  std::map<Hash, Json> blobs;

  bool operator==(const Admission &) const = default;
};

struct Rendered {
  Key key;
  std::string text;

  bool operator==(const Rendered &) const = default;
};

template <class A>
List make(Definition<A> definition) {
  const Key key = definition.key;
  Source source;
  source.key = key;
  source.read = [read = definition.read]() -> Observation {
    const ReadValue<A> value = read();
    if (std::holds_alternative<Unavailable>(value)) return unavailable;
    if (std::holds_alternative<Removed>(value)) return removed;
    return lazycode::schema::encodeValue(std::get<A>(value));
  };
  const auto decode = [](const Json &value) -> std::optional<A> {
    try {
      return lazycode::schema::decodeValue<A>(value);
    } catch (const lazycode::schema::DecodeFailure &) {
      return std::nullopt;
    }
  };
  const auto requireText = [key](const char *kind, std::string text) -> std::string {
    if (text.empty()) throw std::runtime_error("Instruction source " + key + " rendered an empty " + kind);
    return text;
  };
  source.initial = [initial = definition.initial, decode, requireText](const Json &value) -> std::optional<std::string> {
    const std::optional<A> decoded = decode(value);
    if (!decoded) return std::nullopt;
    return requireText("initial", initial(*decoded));
  };
  source.changed = [initial = definition.initial, changed = definition.changed, decode, requireText](
                       const Json &previous, const Json &current) -> std::optional<std::string> {
    const std::optional<A> before = decode(previous);
    const std::optional<A> after = decode(current);
    if (!after) return std::nullopt;
    if (!before) return requireText("initial", initial(*after));
    const std::optional<std::string> text = changed(*before, *after);
    if (!text) return std::nullopt;
    return requireText("changed", *text);
  };
  source.removed = [renderRemoved = definition.removed, decode, requireText](
                       const Json &previous) -> std::optional<std::string> {
    if (!renderRemoved) return std::nullopt;
    const std::optional<A> before = decode(previous);
    if (!before) return std::nullopt;
    const std::optional<std::string> text = (*renderRemoved)(*before);
    if (!text) return std::nullopt;
    return requireText("removed", *text);
  };
  return List{std::move(source)};
}

inline const List empty{};

List combine(const std::vector<List> &values);

ReadResult read(const List &value);

Admission diff(const ReadResult &observed, const std::optional<Values> &previous = std::nullopt);

std::vector<Rendered> renderInitial(const List &value, const std::map<Key, Json> &values);

std::string join(const std::vector<Rendered> &rendered);

std::string renderUpdate(const List &value, const std::map<Key, Json> &previous,
                         const std::map<Key, std::optional<Json>> &delta);

Hash hash(const Json &value);

Values applyHashDelta(const Values &values, const lazycode::schema::instruction::Delta &delta);

template <class A>
struct DiffByKey {
  std::vector<A> added;
  std::vector<A> removed;
  std::vector<std::pair<A, A>> changed;
};

template <class A, class KeyFn, class ChangedFn>
DiffByKey<A> diffByKey(const std::vector<A> &previous, const std::vector<A> &current,
                       KeyFn &&key, ChangedFn &&changed) {
  DiffByKey<A> result;
  std::map<std::string, const A *> previousByKey;
  for (const A &value : previous) previousByKey.emplace(key(value), &value);
  std::map<std::string, bool> currentKeys;
  for (const A &value : current) {
    const std::string valueKey = key(value);
    currentKeys.emplace(valueKey, true);
    const auto before = previousByKey.find(valueKey);
    if (before == previousByKey.end()) {
      result.added.push_back(value);
    } else if (changed(*before->second, value)) {
      result.changed.emplace_back(*before->second, value);
    }
  }
  for (const A &value : previous) {
    if (!currentKeys.contains(key(value))) result.removed.push_back(value);
  }
  return result;
}

template <class A>
std::function<std::string(const std::vector<A> &, const std::vector<A> &)> listUpdate(
    std::function<std::string(const A &)> key, std::function<bool(const A &, const A &)> changed,
    std::function<std::vector<std::string>(const std::vector<A> &)> entries,
    std::function<std::string(const std::vector<A> &)> render,
    std::string replaced, std::string added, std::string changedText,
    std::function<std::string(const std::string &)> removedText) {
  return [key = std::move(key), changed = std::move(changed), entries = std::move(entries),
          render = std::move(render), replaced = std::move(replaced), added = std::move(added),
          changedText = std::move(changedText), removedText = std::move(removedText)](
             const std::vector<A> &previous, const std::vector<A> &current) {
    const DiffByKey<A> difference = diffByKey(previous, current, key, changed);
    if (difference.added.empty() && difference.changed.empty() && difference.removed.empty()) {
      return replaced + "\n" + render(current);
    }
    std::vector<std::string> lines;
    if (!difference.added.empty()) {
      lines.push_back(added);
      for (const std::string &line : entries(difference.added)) lines.push_back(line);
    }
    if (!difference.changed.empty()) {
      lines.push_back(changedText);
      std::vector<A> after;
      after.reserve(difference.changed.size());
      for (const auto &[before, now] : difference.changed) after.push_back(now);
      for (const std::string &line : entries(after)) lines.push_back(line);
    }
    if (!difference.removed.empty()) {
      std::string names;
      for (const A &value : difference.removed) {
        if (!names.empty()) names += ", ";
        names += key(value);
      }
      lines.push_back(removedText(names));
    }
    std::string out;
    for (size_t index = 0; index < lines.size(); index++) {
      if (index != 0) out.push_back('\n');
      out += lines[index];
    }
    return out;
  };
}

}  // namespace lazycode::util::instructions
