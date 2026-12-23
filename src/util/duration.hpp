#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util {

// Compact elapsed time, e.g. "850ms", "12.4s", "3m 5s", "2h 10m" or "1d 4h".
std::string duration(double input);

// Parses Effect-style duration input ("10 seconds", "1h30m", "250 millis",
// "500 micros") into milliseconds, keeping fractions. A negative or
// unparseable input is nullopt.
std::optional<double> parseDuration(std::string_view text);

}  // namespace lazycode::util
