#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lazycode::util::text_boundary {

// Clips text to a budget of UTF-16 code units without ending or starting on
// half a character. Malformed input is kept as it is except at the cut.
std::u16string head(std::u16string_view text, int64_t limit);
std::u16string tail(std::u16string_view text, int64_t limit);

}  // namespace lazycode::util::text_boundary
