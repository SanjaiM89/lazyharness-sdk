#include "util/duration.hpp"

#include <charconv>
#include <cmath>

namespace lazycode::util {
namespace {

std::string number(double value) {
  char buffer[64];
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
  return std::string(buffer, result.ptr);
}

// Number.prototype.toFixed(1): nearest tenth, ties away from zero on the
// exact binary value of the double.
std::string fixed1(double value) {
  const long double exact = static_cast<long double>(value);
  const long double scaled = exact * 10;
  long long units = static_cast<long long>(std::floor(scaled));
  if (scaled - static_cast<long double>(units) >= 0.5L) units++;
  return std::to_string(units / 10) + "." + std::to_string(units % 10);
}

}  // namespace

std::string duration(double input) {
  if (input < 1000) return number(input) + "ms";
  if (input < 60000) return fixed1(input / 1000) + "s";
  if (input < 3600000) {
    const auto minutes = static_cast<long long>(std::floor(input / 60000));
    const auto seconds = static_cast<long long>(std::floor(std::fmod(input, 60000) / 1000));
    return std::to_string(minutes) + "m " + std::to_string(seconds) + "s";
  }
  if (input < 86400000) {
    const auto hours = static_cast<long long>(std::floor(input / 3600000));
    const auto minutes = static_cast<long long>(std::floor(std::fmod(input, 3600000) / 60000));
    return std::to_string(hours) + "h " + std::to_string(minutes) + "m";
  }
  const auto days = static_cast<long long>(std::floor(input / 86400000));
  const auto hours = static_cast<long long>(std::floor(std::fmod(input, 86400000) / 3600000));
  return std::to_string(days) + "d " + std::to_string(hours) + "h";
}

}  // namespace lazycode::util
