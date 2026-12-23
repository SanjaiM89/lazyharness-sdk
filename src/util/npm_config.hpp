#pragma once

#include <string>

#include "schema/codec.hpp"

namespace lazycode::util::npm_config {

// Loads npm's flattened configuration for `dir`, mirroring @npmcli/config:
// built-in defaults, then the global (`dir/etc/npmrc`), user (`~/.npmrc`) and
// project (`dir/.npmrc`) ini files, then npm_config_* environment variables,
// each source overriding the previous one. Keys are camelCased (`key[]`
// entries become arrays), except scoped registry keys like `@acme:registry`,
// which stay verbatim.
schema::Json load(const std::string &dir);

// The configured registry with any trailing slash removed.
std::string registry(const std::string &dir);

}  // namespace lazycode::util::npm_config
