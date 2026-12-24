#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util {

// A gateway's URL as entered, for comparing and building request URLs: http(s)
// only, without its query, hash or trailing slashes, and without `suffix`, the
// path its clients add to it.
std::optional<std::string> gatewayURL(std::string_view input, std::string_view suffix);

}  // namespace lazycode::util
