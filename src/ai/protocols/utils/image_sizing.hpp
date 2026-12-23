#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ai/route/media_protocol.hpp"
#include "util/result.hpp"

namespace lazycode::ai::protocols::utils::image_sizing {

struct Size {
  int width = 0;
  int height = 0;

  bool operator==(const Size &) const = default;
};

// The shared `aspect` and `resolution` fields of an image request.
struct Shape {
  std::optional<std::string> aspect;
  std::optional<std::string> resolution;

  bool operator==(const Shape &) const = default;
};

// What a provider accepts for free width and height.
struct Limits {
  int multiple = 1;
  std::optional<int> minEdge;
  std::optional<int> maxEdge;
  std::optional<double> minPixels;
  std::optional<double> maxPixels;
  // Long edge over short edge.
  std::optional<double> maxRatio;
};

bool isRequested(const Shape &shape);

// `1K` is 1, `2K` is 2, `0.5K` is 0.5; anything else is not a tier.
std::optional<double> tier(const std::string &resolution);

// Free width and height: the tier sets the pixel count (1K is about 1024²),
// the aspect sets the proportions.
Size fit(const Shape &shape, const Limits &limits);

// The listed size closest to the shape: nearest aspect ratio first, then
// nearest pixel count.
Size nearest(const Shape &shape, const std::vector<Size> &sizes);

// Free width and height that must honor the shape; a size that misses it
// fails with the route's unsupported error. nullopt when nothing was
// requested.
lazycode::Result<std::optional<Size>, schema::AIError> exact(const route::media_protocol::Identity &route,
                                                            const Shape &shape, const Limits &limits);

}  // namespace lazycode::ai::protocols::utils::image_sizing
