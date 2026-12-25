#pragma once

#include <map>
#include <optional>
#include <string>

#include "schema/instructions.hpp"

namespace lazycode::test::instructions {

struct Generation {
  std::map<util::instructions::Key, schema::Json> values;
  std::string text;
  bool changed = false;
};

inline util::instructions::Values hashes(
    const std::map<util::instructions::Key, schema::Json> &values) {
  util::instructions::Values result;
  for (const auto &[key, value] : values) result[key] = util::instructions::hash(value);
  return result;
}

inline Generation readInitial(const util::instructions::List &instructions) {
  const util::instructions::ReadResult observed = util::instructions::read(instructions);
  const util::instructions::Admission admitted = util::instructions::diff(observed);
  Generation result;
  for (const auto &[key, value] : admitted.delta) {
    if (value.removed || !value.hash) continue;
    result.values[key] = admitted.blobs.at(*value.hash);
  }
  result.text = util::instructions::join(util::instructions::renderInitial(instructions, result.values));
  result.changed = !admitted.delta.empty();
  return result;
}

inline Generation readUpdate(const util::instructions::List &instructions,
                             const Generation &previous) {
  const util::instructions::ReadResult observed = util::instructions::read(instructions);
  const util::instructions::Admission admitted =
      util::instructions::diff(observed, std::optional<util::instructions::Values>(hashes(previous.values)));
  std::map<util::instructions::Key, std::optional<schema::Json>> delta;
  Generation result;
  result.values = previous.values;
  for (const auto &[key, value] : admitted.delta) {
    if (value.removed) {
      delta[key] = std::nullopt;
      result.values.erase(key);
      continue;
    }
    if (!value.hash) continue;
    const schema::Json &blob = admitted.blobs.at(*value.hash);
    delta[key] = blob;
    result.values[key] = blob;
  }
  result.text = util::instructions::renderUpdate(instructions, previous.values, delta);
  result.changed = !admitted.delta.empty();
  return result;
}

}  // namespace lazycode::test::instructions
