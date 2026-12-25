#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util::config_markdown {

using Json = nlohmann::json;

struct Parsed {
  Json data = Json::object();
  std::string content;
};

// Parses YAML frontmatter, retrying unquoted-colon values as block scalars.
Parsed parse(std::string_view content);

// parse without throwing; invalid content yields no result.
std::optional<Parsed> parseOption(std::string_view content);

// Joins a legacy separate `variant` into a string `model`.
Json joinLegacyVariant(const Json &data);

// Rewrites frontmatter values that other agents write loosely.
std::string sanitize(std::string_view content);

}  // namespace lazycode::util::config_markdown
