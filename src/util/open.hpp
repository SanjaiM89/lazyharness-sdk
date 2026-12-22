#pragma once

#include <string>

namespace lazycode::util {

// Platform boundary for launching the user's browser or default handler.
class Opener {
 public:
  virtual ~Opener() = default;
  virtual void open(const std::string &target) = 0;
};

// Opens a http(s) URL. Throws std::invalid_argument for anything else.
void openUrl(const std::string &input, Opener &opener);

// Opens a path with the platform's default handler.
void openPath(const std::string &path, Opener &opener);

// Canonical form used before opening, like new URL(input).href. Throws
// std::invalid_argument when the value cannot be parsed as a URL.
std::string canonicalUrl(const std::string &input);

}  // namespace lazycode::util
