#include "ai/utils/json.hpp"

#include <stdexcept>

#include <nlohmann/json.hpp>

namespace lazycode::ai::utils::json {

Json decodeJson(std::string_view text) {
  try {
    return nlohmann::json::parse(text.begin(), text.end());
  } catch (const nlohmann::json::exception &error) {
    throw std::runtime_error(error.what());
  }
}

std::string encodeJson(const Json &value) { return value.dump(); }

}  // namespace lazycode::ai::utils::json
