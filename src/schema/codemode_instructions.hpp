#pragma once

#include <optional>
#include <string>

#include "schema/codemode_catalog.hpp"
#include "schema/instructions.hpp"

namespace lazycode::schema::codemode_instructions {

inline constexpr std::string_view KEY = "core/codemode";

inline constexpr std::string_view EMPTY_NOTICE =
    "No Code Mode tools are currently available. Later Code Mode catalog updates may add or remove tools. Do not "
    "call `execute` unless there is at least one available Code Mode tool.";

inline constexpr std::string_view REMOVED_NOTICE =
    "The `execute` tool is no longer available. Permitted tools are now available as direct tool calls.";

std::string render(const codemode_catalog::Catalog &catalog);

std::optional<std::string> update(const codemode_catalog::Catalog &previous,
                                  const codemode_catalog::Catalog &current);

::lazycode::util::instructions::List make(const std::optional<codemode_catalog::Inventory> &inventory);

}  // namespace lazycode::schema::codemode_instructions
