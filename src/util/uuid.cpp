#include "util/uuid.hpp"

#include <cmath>
#include <cstdint>
#include <random>

namespace lazycode::util {
namespace {

std::string randomUuid() {
  static std::random_device device;
  static std::mt19937_64 engine(device());
  static std::uniform_int_distribution<int> byte(0, 255);
  unsigned char bytes[16];
  for (auto &value : bytes) value = static_cast<unsigned char>(byte(engine));
  bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0f) | 0x40);
  bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3f) | 0x80);
  constexpr char hex[] = "0123456789abcdef";
  std::string out;
  for (size_t index = 0; index < sizeof(bytes); index++) {
    if (index == 4 || index == 6 || index == 8 || index == 10) out.push_back('-');
    out.push_back(hex[bytes[index] >> 4]);
    out.push_back(hex[bytes[index] & 0xf]);
  }
  return out;
}

double randomDouble() {
  static std::random_device device;
  static std::mt19937_64 engine(device());
  return std::generate_canonical<double, 53>(engine);
}

}  // namespace

const UuidSource &defaultUuidSource() {
  static const UuidSource source{randomUuid, true, randomDouble};
  return source;
}

std::string numberToString16(double value) {
  constexpr char digits[] = "0123456789abcdef";
  const bool negative = value < 0;
  if (negative) value = -value;
  const double integral = std::floor(value);
  const auto whole = static_cast<uint64_t>(integral);
  std::string out;
  if (whole == 0) {
    out = "0";
  } else {
    uint64_t remaining = whole;
    while (remaining > 0) {
      out.insert(out.begin(), digits[remaining % 16]);
      remaining /= 16;
    }
  }
  double fraction = value - integral;
  if (fraction > 0) {
    std::string tail;
    for (int index = 0; index < 13 && fraction > 0; index++) {
      fraction *= 16;
      const auto digit = static_cast<int>(std::floor(fraction));
      tail.push_back(digits[digit]);
      fraction -= digit;
    }
    out += "." + tail;
  }
  return negative ? "-" + out : out;
}

std::string uuid(const UuidSource &source) {
  const auto fallback = [&source]() {
    const std::string hex = numberToString16(source.random ? source.random() : 0.0);
    return hex.size() > 2 ? hex.substr(2) : "";
  };
  if (!source.randomUUID) return fallback();
  if (!source.secureContext) return fallback();
  try {
    return source.randomUUID();
  } catch (...) {
    return fallback();
  }
}

std::string uuid() { return uuid(defaultUuidSource()); }

}  // namespace lazycode::util
