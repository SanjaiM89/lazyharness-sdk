#include "ai/secret.hpp"

#include <utility>

namespace lazycode::ai {

Secret Secret::make(std::string value) { return Secret(std::move(value)); }

std::string Secret::value(const std::string &key) { return key; }

std::string Secret::value(const Secret &key) { return key.value_; }

bool Secret::isPlaceholder(const Secret &secret) { return secret.value_ == REDACTED; }

std::string Secret::toString() const { return std::string(REDACTED); }

lazycode::schema::Json Secret::toJSON() const { return std::string(REDACTED); }

std::ostream &operator<<(std::ostream &out, const Secret &secret) { return out << secret.toString(); }

std::string secretValue(const ApiKeyInput &key) {
  if (const auto *text = std::get_if<std::string>(&key)) return *text;
  return Secret::value(std::get<Secret>(key));
}

}  // namespace lazycode::ai
