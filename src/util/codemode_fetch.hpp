#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <string>

namespace lazycode::util::codemode_fetch {

using Json = nlohmann::json;

// Whether a fetch call may be aborted and sent again when a run resumes.
bool idempotent(const Json &init);

struct Display {
  std::string method;
  std::string url;

  bool operator==(const Display &) const = default;
};

// What to show for a fetch call: its method and URL.
Display display(const Json &input, const Json &init);

}  // namespace lazycode::util::codemode_fetch
