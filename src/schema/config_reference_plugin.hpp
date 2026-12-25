#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "schema/config.hpp"
#include "schema/reference.hpp"

namespace lazycode::schema::config_reference_plugin {

// A reference alias is non-empty and contains no slash, whitespace, backtick or
// comma.
bool validAlias(std::string_view name);

// Resolves configured references across documents. A document's directory is
// its own path's directory, or `directory` when the document has no path.
// Later documents replace a source with the same alias.
std::vector<std::pair<std::string, reference::Source>> resolve(const std::vector<config::Entry> &entries,
                                                              const std::string &directory,
                                                              const std::string &home);

}  // namespace lazycode::schema::config_reference_plugin
