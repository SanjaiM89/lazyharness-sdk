#pragma once

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace lazycode::util::error_summary {

using Code = std::variant<std::string, double>;

// One entry in the cause chain, without its stack.
struct Summary {
  std::string type;
  std::optional<std::string> message;
  std::optional<Code> code;
  std::optional<double> errnoValue;

  bool operator==(const Summary &) const = default;
};

// A JS-style error record: the fields the upstream schema decodes from an
// error object, plus its cause. The port has no single exception hierarchy
// carrying causes, so callers hand over this record instead of `unknown`.
struct ErrorLike {
  std::optional<std::string> tag;      // `_tag`
  std::optional<std::string> name;     // Error.name
  std::optional<std::string> message;
  std::optional<Code> code;
  std::optional<double> errnoValue;
  std::shared_ptr<ErrorLike> cause;
};

// Stacks are omitted; each entry keeps the classification and message of one
// error in the cause chain (at most 8, stopping on a cycle).
std::vector<Summary> from(const std::shared_ptr<ErrorLike> &error);
std::vector<Summary> from(const ErrorLike &error);

}  // namespace lazycode::util::error_summary
