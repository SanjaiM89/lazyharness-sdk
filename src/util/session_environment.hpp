#pragma once

#include <map>
#include <optional>
#include <string>

namespace lazycode::util::session_environment {

using Variables = std::map<std::string, std::string>;

class Store {
 public:
  std::optional<Variables> get(const std::string &sessionID) const;
  void set(const std::string &sessionID, Variables variables);
  void clear(const std::string &sessionID);

 private:
  std::map<std::string, Variables> environments_;
};

}  // namespace lazycode::util::session_environment
