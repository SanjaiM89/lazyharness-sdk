#pragma once

#include <ostream>
#include <string>
#include <variant>

#include "schema/codec.hpp"

namespace lazycode::ai {

// A credential that never prints itself: toString and toJSON give
// "<redacted>". value() is the only way to read it.
class Secret {
 public:
  static Secret make(std::string value);

  // The key itself; a plain string is its own value.
  static std::string value(const std::string &key);
  static std::string value(const Secret &key);

  // Whether the secret is the "<redacted>" placeholder a printed one leaves.
  static bool isPlaceholder(const Secret &secret);

  [[nodiscard]] std::string toString() const;
  [[nodiscard]] lazycode::schema::Json toJSON() const;

 private:
  explicit Secret(std::string value) : value_(std::move(value)) {}
  std::string value_;
};

// Printing a secret never shows its value.
std::ostream &operator<<(std::ostream &out, const Secret &secret);

// An API key: a plain string or a Secret.
using ApiKeyInput = std::variant<std::string, Secret>;
std::string secretValue(const ApiKeyInput &key);

inline constexpr std::string_view REDACTED = "<redacted>";

}  // namespace lazycode::ai
