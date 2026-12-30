#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace lazycode::schema::plugin::source_package {

using Exists = std::function<bool(const std::string &)>;

// Resolves the node_modules target a plugin import would look in for a
// package specifier that failed to load. Package-internal `#` imports and
// found package manifests return nothing. The search walks from the importer's
// directory up to the nearest package.json; without one, it falls back to the
// importer's directory. When `exists` is empty the real filesystem is checked.
std::optional<std::string> missingPackageTarget(std::string_view specifier, std::string_view importer,
                                                const Exists &exists = {});

}  // namespace lazycode::schema::plugin::source_package
