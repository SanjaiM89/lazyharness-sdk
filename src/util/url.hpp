#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazycode::util {

// A parsed absolute URL with the pieces of the WHATWG URL API the core uses:
// hostname/origin/pathname for identity comparisons and mutable
// URLSearchParams-style query editing.
class Url {
 public:
  static std::optional<Url> parse(std::string_view value);

  [[nodiscard]] const std::string &scheme() const { return scheme_; }
  [[nodiscard]] const std::string &hostname() const { return hostname_; }
  [[nodiscard]] const std::string &port() const { return port_; }
  [[nodiscard]] const std::string &pathname() const { return pathname_; }
  [[nodiscard]] const std::string &hash() const { return hash_; }
  [[nodiscard]] std::string host() const;
  [[nodiscard]] std::string origin() const;
  [[nodiscard]] std::string search() const;
  [[nodiscard]] std::string href() const;

  [[nodiscard]] const std::vector<std::pair<std::string, std::string>> &searchParams() const { return query_; }
  [[nodiscard]] bool hasSearchParam(std::string_view key) const;
  [[nodiscard]] std::optional<std::string> getSearchParam(std::string_view key) const;
  void setSearchParam(const std::string &key, const std::string &value);
  void deleteSearchParam(std::string_view key);
  void appendSearchParam(const std::string &key, const std::string &value);

  bool operator==(const Url &) const = default;

 private:
  bool hasAuthority_ = false;
  std::string scheme_;
  std::string username_;
  std::string password_;
  std::string hostname_;
  std::string port_;
  std::string pathname_;
  std::vector<std::pair<std::string, std::string>> query_;
  std::string hash_;
};

}  // namespace lazycode::util
