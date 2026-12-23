#include "ai/headers.hpp"

#include <utility>

namespace lazycode::ai {

Headers::Headers(std::map<std::string, std::string> input) {
  for (auto &[name, value] : input) entries_.emplace_back(std::move(name), std::move(value));
}

Headers::Headers(std::vector<std::pair<std::string, std::string>> input) : entries_(std::move(input)) {}

bool Headers::same(std::string_view left, std::string_view right) {
  if (left.size() != right.size()) return false;
  for (size_t index = 0; index < left.size(); ++index) {
    if (std::tolower(static_cast<unsigned char>(left[index])) !=
        std::tolower(static_cast<unsigned char>(right[index]))) {
      return false;
    }
  }
  return true;
}

std::optional<std::string> Headers::get(std::string_view name) const {
  for (const auto &[key, value] : entries_) {
    if (same(key, name)) return value;
  }
  return std::nullopt;
}

void Headers::set(std::string name, std::string value) {
  for (auto &[key, existing] : entries_) {
    if (same(key, name)) {
      existing = std::move(value);
      return;
    }
  }
  entries_.emplace_back(std::move(name), std::move(value));
}

void Headers::setAll(const Headers &other) {
  for (const auto &[name, value] : other.entries_) set(name, value);
}

void Headers::remove(std::string_view name) {
  entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                               [&](const auto &item) { return same(item.first, name); }),
                 entries_.end());
}

std::map<std::string, std::string> Headers::toMap() const {
  std::map<std::string, std::string> out;
  for (const auto &[name, value] : entries_) out[name] = value;
  return out;
}

}  // namespace lazycode::ai
