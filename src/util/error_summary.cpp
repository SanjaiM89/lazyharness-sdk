#include "util/error_summary.hpp"

#include <set>

namespace lazycode::util::error_summary {

std::vector<Summary> from(const std::shared_ptr<ErrorLike> &error) {
  std::vector<Summary> errors;
  std::set<const ErrorLike *> seen;
  std::shared_ptr<ErrorLike> current = error;
  while (current && seen.find(current.get()) == seen.end() && errors.size() < 8) {
    seen.insert(current.get());
    Summary entry;
    if (current->tag) {
      entry.type = *current->tag;
    } else if (current->name) {
      entry.type = *current->name;
    } else {
      entry.type = "unknown";
    }
    if (current->message && !current->message->empty()) entry.message = *current->message;
    entry.code = current->code;
    entry.errnoValue = current->errnoValue;
    errors.push_back(std::move(entry));
    current = current->cause;
  }
  return errors;
}

std::vector<Summary> from(const ErrorLike &error) {
  // Walk without cloning: follow `cause` pointers starting at the stack value.
  std::vector<Summary> errors;
  std::set<const ErrorLike *> seen;
  const ErrorLike *current = &error;
  while (current != nullptr && seen.find(current) == seen.end() && errors.size() < 8) {
    seen.insert(current);
    Summary entry;
    if (current->tag) {
      entry.type = *current->tag;
    } else if (current->name) {
      entry.type = *current->name;
    } else {
      entry.type = "unknown";
    }
    if (current->message && !current->message->empty()) entry.message = *current->message;
    entry.code = current->code;
    entry.errnoValue = current->errnoValue;
    errors.push_back(std::move(entry));
    current = current->cause.get();
  }
  return errors;
}

}  // namespace lazycode::util::error_summary
