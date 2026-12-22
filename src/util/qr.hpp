#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::qr {

using Modules = std::vector<std::vector<bool>>;

// Encodes text as UTF-8 into the smallest QR Code that fits. Rows of modules
// without a quiet zone; true is dark.
Modules encode(std::string_view text);

struct SvgOptions {
  int border = 1;
  std::string blackColor = "black";
  std::string whiteColor = "white";
};

// Renders text as an SVG QR Code with 10-unit modules and a quiet zone of
// border modules.
std::string renderSVG(std::string_view text, const SvgOptions &options = {});

struct UnicodeOptions {
  int border = 1;
};

// Renders text for a terminal, two modules per character with half blocks.
std::string renderUnicodeCompact(std::string_view text, const UnicodeOptions &options = {});

}  // namespace lazycode::util::qr
