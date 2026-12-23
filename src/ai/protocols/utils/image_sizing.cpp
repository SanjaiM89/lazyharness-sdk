#include "ai/protocols/utils/image_sizing.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <regex>
#include <string>

namespace lazycode::ai::protocols::utils::image_sizing {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

double aspectRatio(const Shape &shape) {
  const std::string value = shape.aspect.value_or("1:1");
  const size_t colon = value.find(':');
  const double width = std::stod(value.substr(0, colon));
  const double height = std::stod(value.substr(colon + 1));
  return width / height;
}

double targetPixels(const Shape &shape) {
  const double scale = tier(shape.resolution.value_or("1K")).value_or(1);
  return std::pow(scale * 1024, 2);
}

// `Number(value.toFixed(6))`.
double fixed6(double value) {
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%.6f", value);
  return std::stod(buffer);
}

std::string fixed2(double value) {
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%.2f", value);
  return buffer;
}

int gcd(int a, int b) { return b == 0 ? a : gcd(b, a % b); }

// A size more than 2% off the requested aspect or more than sqrt(2) per edge
// off the requested tier.
std::optional<std::string> missed(const Shape &shape, const Size &size) {
  const bool aspectMissed =
      shape.aspect &&
      std::abs(std::log(static_cast<double>(size.width) / size.height / aspectRatio(shape))) > 0.02;
  const auto requestedTier = shape.resolution ? tier(*shape.resolution) : std::nullopt;
  const bool resolutionMissed =
      shape.resolution &&
      (!requestedTier ||
       std::abs(std::log2(std::sqrt(static_cast<double>(size.width) * size.height) / (*requestedTier * 1024))) >
           0.5);
  if (!aspectMissed && !resolutionMissed) return std::nullopt;
  std::string out;
  for (const auto &value : {shape.aspect, shape.resolution}) {
    if (!value) continue;
    if (!out.empty()) out += " at ";
    out += *value;
  }
  return out;
}

std::string describe(const Size &size) {
  const int divisor = gcd(size.width, size.height);
  const int width = size.width / divisor;
  const int height = size.height / divisor;
  const std::string ratio = width <= 32 && height <= 32
                               ? std::to_string(width) + ":" + std::to_string(height)
                               : fixed2(static_cast<double>(size.width) / size.height) + ":1";
  return std::to_string(size.width) + "x" + std::to_string(size.height) + " (" + ratio + ")";
}

}  // namespace

bool isRequested(const Shape &shape) { return shape.aspect.has_value() || shape.resolution.has_value(); }

std::optional<double> tier(const std::string &resolution) {
  static const std::regex pattern(R"(^(\d+(?:\.\d+)?)k$)", std::regex::icase);
  std::smatch match;
  if (!std::regex_match(resolution, match, pattern)) return std::nullopt;
  return std::stod(match[1].str());
}

Size fit(const Shape &shape, const Limits &limits) {
  const double maxRatio = limits.maxRatio.value_or(kInfinity);
  const double ratio = std::min(maxRatio, std::max(1 / maxRatio, aspectRatio(shape)));
  const double area = targetPixels(shape);
  const double width = std::sqrt(area * ratio);
  const double height = std::sqrt(area / ratio);
  const double minEdge = limits.minEdge ? static_cast<double>(*limits.minEdge) : 0.0;
  const double maxEdge = limits.maxEdge ? static_cast<double>(*limits.maxEdge) : kInfinity;
  const double up = std::max(minEdge / std::min(width, height), std::sqrt(limits.minPixels.value_or(0.0) / area));
  const double scaled = std::max(1.0, up);
  const double down = std::min(maxEdge / (std::max(width, height) * scaled),
                               std::sqrt(limits.maxPixels.value_or(kInfinity) / area) / scaled);
  // Round away from a limit the size reached, including one it lands on
  // exactly, so it never crosses it.
  const auto snap = [&](double edge) {
    const double raw = fixed6((edge * scaled * std::min(1.0, down)) / limits.multiple);
    double rounded = 0;
    if (down <= 1) {
      rounded = std::floor(raw);
    } else if (up >= 1) {
      rounded = std::ceil(raw);
    } else {
      rounded = std::floor(raw + 0.5);
    }
    return static_cast<int>(std::max<double>(limits.multiple, rounded * limits.multiple));
  };
  return Size{snap(width), snap(height)};
}

Size nearest(const Shape &shape, const std::vector<Size> &sizes) {
  const double ratio = std::log(aspectRatio(shape));
  const double area = std::log(targetPixels(shape));
  const auto distance = [ratio, area](const Size &size) {
    return std::array<double, 2>{std::abs(std::log(static_cast<double>(size.width) / size.height) - ratio),
                                 std::abs(std::log(static_cast<double>(size.width) * size.height) - area)};
  };
  Size best = sizes.front();
  for (const Size &size : sizes) {
    const auto [sizeRatio, sizeArea] = distance(size);
    const auto [bestRatio, bestArea] = distance(best);
    if (std::abs(sizeRatio - bestRatio) > 1e-9) {
      if (sizeRatio < bestRatio) best = size;
      continue;
    }
    if (sizeArea < bestArea) best = size;
  }
  return best;
}

lazycode::Result<std::optional<Size>, schema::AIError> exact(const route::media_protocol::Identity &route,
                                                            const Shape &shape, const Limits &limits) {
  using ExactOutcome = lazycode::Result<std::optional<Size>, schema::AIError>;
  if (!isRequested(shape)) return ExactOutcome::ok(std::nullopt);
  const Size size = fit(shape, limits);
  const auto requested = missed(shape, size);
  if (!requested) return ExactOutcome::ok(size);
  return ExactOutcome::err(route.unsupported(
      shape.resolution ? "media.resolution" : "media.aspect",
      route.name + " can't render " + *requested + "; the closest size it takes is " + describe(size) +
          ". Change aspect or resolution, or set the size in native"));
}

}  // namespace lazycode::ai::protocols::utils::image_sizing
