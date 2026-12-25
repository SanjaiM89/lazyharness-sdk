#include "schema/config_mcp_plugin.hpp"

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace lazycode::schema::config_mcp_plugin {

namespace {

void mergeTimeout(mcp::TimeoutConfig &into, const mcp::TimeoutConfig &overlay) {
  if (overlay.startup) into.startup = overlay.startup;
  if (overlay.catalog) into.catalog = overlay.catalog;
  if (overlay.execution) into.execution = overlay.execution;
}

std::optional<mcp::TimeoutConfig> &timeoutOf(mcp::ServerConfig &server) {
  if (auto *local = std::get_if<mcp::LocalConfig>(&server)) return local->timeout;
  return std::get<mcp::RemoteConfig>(server).timeout;
}

}  // namespace

std::map<std::string, mcp::ServerConfig> resolveServers(const std::vector<config::Entry> &entries) {
  std::vector<const config::Document *> documents;
  for (const config::Entry &entry : entries) {
    if (const auto *document = std::get_if<config::Document>(&entry)) documents.push_back(document);
  }

  mcp::TimeoutConfig globalTimeout;
  for (const config::Document *document : documents) {
    if (!document->info.mcp || !document->info.mcp->timeout) continue;
    mergeTimeout(globalTimeout, *document->info.mcp->timeout);
  }

  std::map<std::string, mcp::ServerConfig> servers;
  for (const config::Document *document : documents) {
    if (!document->info.mcp || !document->info.mcp->servers) continue;
    for (const auto &[name, server] : *document->info.mcp->servers) servers[name] = server;
  }

  for (auto &[name, server] : servers) {
    (void)name;
    mcp::TimeoutConfig timeout = globalTimeout;
    auto &own = timeoutOf(server);
    if (own) mergeTimeout(timeout, *own);
    own = timeout;
  }
  return servers;
}

}  // namespace lazycode::schema::config_mcp_plugin
