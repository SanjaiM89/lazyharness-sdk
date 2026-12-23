#include "ai/schema/tools.hpp"

namespace lazycode::ai::schema {

// Default wire representation for a raw tool result value: a string is text,
// anything else is JSON.
ToolResultValue defaultToolResultValue(const Json &value) {
  if (value.is_string()) return ToolResultText{value};
  return ToolResultJson{value};
}

}  // namespace lazycode::ai::schema
