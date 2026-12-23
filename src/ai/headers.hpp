#pragma once

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazycode::ai {

// HTTP headers with case-insensitive lookup, preserving the original names.
class Headers {
 public:
  Headers() = default;
  explicit Headers(std::map<std::string, std::string> input);
  explicit Headers(std::vector<std::pair<std::string, std::string>> input);

  [[nodiscard]] std::optional<std::string> get(std::string_view name) const;
  void set(std::string name, std::string value);
  void setAll(const Headers &other);
  void remove(std::string_view name);
  [[nodiscard]] const std::vector<std::pair<std::string, std::string>> &entries() const { return entries_; }
  [[nodiscard]] std::map<std::string, std::string> toMap() const;

 private:
  static bool same(std::string_view left, std::string_view right);

  std::vector<std::pair<std::string, std::string>> entries_;
};

}  // namespace lazycode::ai
