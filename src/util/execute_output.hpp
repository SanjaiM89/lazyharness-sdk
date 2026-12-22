#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util {

struct ExecuteOutput {
  std::optional<std::string> json;
  std::optional<std::string> rest;
  std::string text;
};

// Code Mode's execute output for display: a JSON result is indented into
// `json`, optional "Warnings:"/"Logs:" sections into `rest`, and `text` joins
// them.
ExecuteOutput formatExecuteOutput(std::string_view output);

}  // namespace lazycode::util
