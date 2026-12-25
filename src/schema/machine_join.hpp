#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/machine.hpp"

namespace lazycode::schema::machine::join {

inline constexpr std::string_view PREFIX = "ocjoin_";
// Longer than any join string this home prints, so a hostile one is refused
// before it is decoded.
inline constexpr size_t MAX_LENGTH = 4096;

struct Value {
  int v = 1;
  std::vector<uint8_t> home;
  std::vector<uint8_t> secret;
  int64_t expires = 0;
  std::vector<InviteReach> reach;

  bool operator==(const Value &) const = default;
};

std::string encode(const Value &value);

// Encoded length of a join string carrying `reach` and `expires` (every
// 32-byte key encodes to 43 base64url chars).
size_t encodedLength(const std::vector<InviteReach> &reach, int64_t expires);

std::optional<Value> decode(std::string_view text);

}  // namespace lazycode::schema::machine::join
