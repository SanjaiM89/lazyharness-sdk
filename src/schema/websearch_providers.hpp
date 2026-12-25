#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/credential.hpp"
#include "schema/websearch.hpp"
#include "util/app.hpp"

namespace lazycode::schema::websearch_providers {

struct Definition {
  std::string id;
  std::string name;
  std::string env;
  bool requiresKey = false;

  bool operator==(const Definition &) const = default;
};

// The built-in providers in the order they are registered.
const std::vector<Definition> &definitions();

// A usable key is a key credential with a non-empty secret.
bool isKey(const std::optional<credential::Value> &value);

std::string requiresKeyMessage(std::string_view name);

// --- Exa ---------------------------------------------------------------

inline constexpr std::string_view EXA_ENDPOINT = "https://mcp.exa.ai/mcp";
std::string exaUrl(const std::optional<credential::Value> &credential);
Json exaArguments(std::string_view query);
std::vector<websearch::Result> parseExaResults(std::string_view text);

// --- Firecrawl ---------------------------------------------------------

inline constexpr std::string_view FIRECRAWL_ENDPOINT = "https://mcp.firecrawl.dev/v2/mcp";
Json firecrawlArguments(std::string_view query);
std::map<std::string, std::string> firecrawlHeaders(const util::app::Info &app,
                                                    const std::optional<credential::Value> &credential);
std::vector<websearch::Result> parseFirecrawlResults(std::string_view text);

// --- Perplexity --------------------------------------------------------

inline constexpr std::string_view PERPLEXITY_ENDPOINT = "https://api.perplexity.ai/search";
Json perplexityBody(std::string_view query);
std::map<std::string, std::string> perplexityHeaders(const util::app::Info &app,
                                                     const std::optional<credential::Value> &credential);
std::vector<websearch::Result> parsePerplexityJson(const Json &value);
std::vector<websearch::Result> parsePerplexityResults(std::string_view body);

// --- Tavily ------------------------------------------------------------

inline constexpr std::string_view TAVILY_ENDPOINT = "https://api.tavily.com/search";
Json tavilyBody(std::string_view query);
std::map<std::string, std::string> tavilyHeaders(const util::app::Info &app,
                                                 const std::optional<credential::Value> &credential);
std::vector<websearch::Result> parseTavilyJson(const Json &value);
std::vector<websearch::Result> parseTavilyResults(std::string_view body);

// --- Parallel ----------------------------------------------------------

inline constexpr std::string_view PARALLEL_ENDPOINT = "https://search.parallel.ai/mcp";
Json parallelArguments(std::string_view query);
std::map<std::string, std::string> parallelHeaders(const util::app::Info &app,
                                                   const std::optional<credential::Value> &credential);
std::vector<websearch::Result> parseParallelResult(const Json &result);

// --- TinyFish ----------------------------------------------------------

inline constexpr std::string_view TINYFISH_ENDPOINT = "https://agent.tinyfish.ai/mcp";
inline constexpr std::string_view TINYFISH_MISSING_SESSION =
    "TinyFish MCP initialize did not return an Mcp-Session-Id header";
Json tinyfishInitializeBody();
Json tinyfishInitializedBody();
Json tinyfishArguments(std::string_view query);
std::map<std::string, std::string> tinyfishHeaders(const util::app::Info &app,
                                                   const std::optional<credential::Value> &credential,
                                                   const std::optional<std::string> &session = std::nullopt);
std::vector<websearch::Result> parseTinyfishResults(std::string_view text);

}  // namespace lazycode::schema::websearch_providers
