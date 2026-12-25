#pragma once

#include <optional>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/formatter.hpp"

namespace lazycode::schema::config_formatter_plugin {

// Documents apply from lowest to highest priority. A boolean resets everything
// before it; an object merges each named formatter's supplied fields over the
// same name from earlier objects, with environment maps merged too.
std::optional<config::formatter::Info> resolve(const std::vector<config::Entry> &entries);

}  // namespace lazycode::schema::config_formatter_plugin
