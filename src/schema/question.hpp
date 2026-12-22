#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::question {

struct Option {
  // Display text (1-5 words, concise).
  std::string label;
  // Explanation of choice.
  std::string description;

  bool operator==(const Option &) const = default;
};

struct Prompt {
  // Complete question.
  std::string question;
  // Very short label (max 30 chars).
  std::string header;
  // Available choices.
  std::vector<Option> options;
  // Allow selecting multiple choices.
  std::optional<bool> multiple;

  bool operator==(const Prompt &) const = default;
};

using Answer = std::vector<std::string>;

}  // namespace lazycode::schema::question

namespace lazycode::schema {

template <>
struct Codec<question::Prompt> {
  static question::Prompt decode(const Json &value);
  static Json encode(const question::Prompt &value);
};

}  // namespace lazycode::schema
