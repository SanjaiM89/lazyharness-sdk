#pragma once

#include <string>

namespace lazycode::ai::schema {

// Branded upstream strings are plain aliases here; the brand constructors are
// identities, so `.make` disappears (see DIVERGENCES.md).
using ProtocolID = std::string;
using RouteID = std::string;
using ModelID = std::string;
using ProviderID = std::string;
using ResponseID = std::string;
using ContentBlockID = std::string;
using ToolCallID = std::string;

}  // namespace lazycode::ai::schema
