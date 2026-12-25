#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::slug {

const std::vector<std::string_view> &adjectives();
const std::vector<std::string_view> &nouns();

// A random "adjective-noun" session slug.
std::string create();

}  // namespace lazycode::util::slug
