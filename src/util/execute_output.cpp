#include "util/execute_output.hpp"

#include <nlohmann/json.hpp>

namespace lazycode::util {
namespace {

std::optional<std::string> indentedJson(std::string_view text) {
  if (!text.starts_with("{") && !text.starts_with("[")) return std::nullopt;
  nlohmann::json decoded = nlohmann::json::parse(text, nullptr, false);
  if (decoded.is_discarded()) return std::nullopt;
  return decoded.dump(2);
}

bool isTrimSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

std::string trim(std::string_view text) {
  size_t start = 0;
  size_t end = text.size();
  while (start < end && isTrimSpace(text[start])) start++;
  while (end > start && isTrimSpace(text[end - 1])) end--;
  return std::string(text.substr(start, end - start));
}

}  // namespace

ExecuteOutput formatExecuteOutput(std::string_view output) {
  size_t end = std::string::npos;
  for (const std::string_view marker : {"\n\nWarnings:\n", "\n\nLogs:\n"}) {
    const size_t found = output.find(marker);
    if (found != std::string_view::npos && (end == std::string_view::npos || found < end)) end = found;
  }
  const std::string result(output.substr(0, end == std::string_view::npos ? output.size() : end));
  std::optional<std::string> rest;
  if (end != std::string_view::npos) rest = trim(output.substr(end));

  std::optional<std::string> json = indentedJson(result);
  const std::string shown = json ? *json : result;
  return {json, rest, rest ? shown + "\n\n" + *rest : shown};
}

}  // namespace lazycode::util
