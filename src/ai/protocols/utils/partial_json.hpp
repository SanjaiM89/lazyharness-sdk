#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

#include "ai/protocols/utils/partial_json_options.hpp"
#include "ai/utils/json.hpp"

namespace lazycode::ai::protocols::utils::partial_json {

// The input ended where a value was still expected.
class PartialJSON : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The input is not JSON and cannot be made valid by completing it.
class MalformedJSON : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Parse complete or incomplete JSON, restricted by the supplied partial-value
// flags.
lazycode::ai::utils::json::Json parseJSON(std::string_view jsonString, int allowPartial = Allow::ALL);

// Upstream's alias for parseJSON.
lazycode::ai::utils::json::Json parse(std::string_view jsonString, int allowPartial = Allow::ALL);

}  // namespace lazycode::ai::protocols::utils::partial_json
