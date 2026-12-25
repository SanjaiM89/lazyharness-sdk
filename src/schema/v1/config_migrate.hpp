#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config/agent.hpp"
#include "schema/config/command.hpp"
#include "schema/config/mcp.hpp"
#include "schema/config/model.hpp"
#include "schema/config/provider.hpp"
#include "schema/mcp.hpp"
#include "schema/permission.hpp"
#include "schema/v1/config_agent.hpp"
#include "schema/v1/config_command.hpp"
#include "schema/v1/config_mcp.hpp"
#include "schema/v1/config_permission.hpp"
#include "schema/v1/config_provider.hpp"

namespace lazycode::schema::config_migrate_v1 {

using OrderedJson = nlohmann::ordered_json;

// Maps v1 permission/tool keys onto renamed v2 tool actions.
std::string normalizeAction(const std::string &action);
std::string renamedTool(const std::string &action);

std::optional<std::vector<permission::Rule>> permissions(const std::optional<config_permission_v1::Info> &info);

config::agent::Info migrateAgent(const config_agent_v1::Info &info);
config::command::Info migrateCommand(const config_command_v1::Info &info);

std::optional<config::model::Selection> modelSelection(const std::optional<std::string> &input,
                                                       const std::optional<std::string> &variant = std::nullopt);

// V1 had a single MCP timeout, so a bare number bounds every phase.
mcp::TimeoutConfig migrateMcpTimeout(int64_t timeout);
mcp::ServerConfig migrateMcp(const config_mcp_v1::Info &info);

config::provider::Info migrateProvider(const std::string &sourceID, const config_provider_v1::Info &info);
config::provider::ModelConfig migrateModel(const config_provider_v1::Model &info,
                                           const std::optional<std::string> &npm);

// Renames retired provider IDs in V1 fields and the shared top-level model.
std::string providerID(const std::string &input);

// Built-in provider routes are native package specifiers; only npm packages
// load through the AI SDK.
std::string packageSpecifier(const std::string &npm);

}  // namespace lazycode::schema::config_migrate_v1
