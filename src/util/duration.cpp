#include "util/duration.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <stdexcept>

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

std::optional<double> parseDuration(std::string_view text) {
  double total = 0;
  bool any = false;
  std::size_t index = 0;
  const auto skipSpace = [&] {
    while (index < text.size() && std::isspace(static_cast<unsigned char>(text[index])) != 0) index++;
  };
  skipSpace();
  while (index < text.size()) {
    const std::size_t numberStart = index;
    while (index < text.size() &&
           (std::isdigit(static_cast<unsigned char>(text[index])) != 0 || text[index] == '.')) {
      index++;
    }
    if (index == numberStart) return std::nullopt;
    double number = 0;
    try {
      number = std::stod(std::string(text.substr(numberStart, index - numberStart)));
    } catch (const std::exception &) {
      return std::nullopt;
    }
    skipSpace();
    const std::size_t unitStart = index;
    while (index < text.size() && std::isalpha(static_cast<unsigned char>(text[index])) != 0) index++;
    std::string unit(text.substr(unitStart, index - unitStart));
    std::transform(unit.begin(), unit.end(), unit.begin(),
                   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    double factor = 0;
    if (unit == "ns" || unit == "nano" || unit == "nanos" || unit == "nanosecond" || unit == "nanoseconds") {
      factor = 0.000001;
    } else if (unit == "us" || unit == "micro" || unit == "micros" || unit == "microsecond" ||
               unit == "microseconds") {
      factor = 0.001;
    } else if (unit == "ms" || unit == "milli" || unit == "millis" || unit == "millisecond" ||
               unit == "milliseconds") {
      factor = 1;
    } else if (unit == "s" || unit == "sec" || unit == "secs" || unit == "second" || unit == "seconds") {
      factor = 1000;
    } else if (unit == "m" || unit == "min" || unit == "mins" || unit == "minute" || unit == "minutes") {
      factor = 60 * 1000;
    } else if (unit == "h" || unit == "hour" || unit == "hours") {
      factor = 60 * 60 * 1000;
    } else if (unit == "d" || unit == "day" || unit == "days") {
      factor = 24 * 60 * 60 * 1000;
    } else if (unit == "w" || unit == "week" || unit == "weeks") {
      factor = 7 * 24 * 60 * 60 * 1000;
    } else {
      return std::nullopt;
    }
    total += number * factor;
    any = true;
    skipSpace();
  }
  if (!any || !std::isfinite(total) || total < 0) return std::nullopt;
  return total;
}

}  // namespace lazycode::util
