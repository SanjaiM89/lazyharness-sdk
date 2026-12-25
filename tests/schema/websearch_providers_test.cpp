#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/credential.hpp"
#include "schema/websearch_providers.hpp"
#include "util/app.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::websearch_providers;

namespace {

const lazycode::util::app::Info APP{"opencode", "test", "unknown"};

std::optional<credential::Value> keyCredential(const std::string &key) {
  return credential::Value{credential::Key{key, std::nullopt}};
}

std::optional<credential::Value> externalCredential() {
  return credential::Value{credential::External{"sso", std::nullopt}};
}

websearch::Result result(const std::string &url, std::optional<std::string> title = std::nullopt,
                         std::optional<std::string> content = std::nullopt,
                         std::optional<double> published = std::nullopt) {
  websearch::Result value;
  value.url = url;
  value.title = std::move(title);
  value.content = std::move(content);
  value.time.published = published;
  return value;
}

}  // namespace

TEST_CASE("WebSearchProviders describes built-in providers and key rules", "[websearch-providers]") {
  const auto &list = definitions();
  REQUIRE(list.size() == 6);
  CHECK(list[0] == Definition{"exa", "Exa", "EXA_API_KEY", false});
  CHECK(list[1] == Definition{"firecrawl", "Firecrawl", "FIRECRAWL_API_KEY", false});
  CHECK(list[2] == Definition{"parallel", "Parallel", "PARALLEL_API_KEY", false});
  CHECK(list[3] == Definition{"perplexity", "Perplexity", "PERPLEXITY_API_KEY", true});
  CHECK(list[4] == Definition{"tavily", "Tavily", "TAVILY_API_KEY", false});
  CHECK(list[5] == Definition{"tinyfish", "TinyFish", "TINYFISH_API_KEY", false});

  CHECK(isKey(keyCredential("secret")));
  CHECK_FALSE(isKey(keyCredential("")));
  CHECK_FALSE(isKey(externalCredential()));
  CHECK_FALSE(isKey(credential::Value{credential::OAuth{"method", "refresh", "access", 0, std::nullopt}}));
  CHECK_FALSE(isKey(std::nullopt));
  CHECK(requiresKeyMessage("Perplexity") == "Connect Perplexity with an API key to use web search");
}

TEST_CASE("WebSearchExa builds requests and parses text results", "[websearch-providers]") {
  CHECK(exaUrl(keyCredential("exa secret")) == "https://mcp.exa.ai/mcp?exaApiKey=exa+secret");
  CHECK(exaUrl(keyCredential("a+b&c=d")) == "https://mcp.exa.ai/mcp?exaApiKey=a%2Bb%26c%3Dd");
  CHECK(exaUrl(keyCredential("")) == "https://mcp.exa.ai/mcp?exaApiKey=");
  CHECK(exaUrl(std::nullopt) == "https://mcp.exa.ai/mcp");
  CHECK(exaUrl(externalCredential()) == "https://mcp.exa.ai/mcp");
  CHECK(EXA_ENDPOINT == "https://mcp.exa.ai/mcp");

  CHECK(exaArguments("effect typescript") == Json{{"query", "effect typescript"}, {"numResults", 8}});

  const std::string fixture =
      "URL: https://effect.website\n"
      "Title: Effect\n"
      "Published: 2026-07-25T00:00:00.000Z\n"
      "Highlights:\n"
      "Effect documentation\n"
      "\n\n---\n\n"
      "URL: https://example.com\n"
      "Title: N/A\n"
      "Published: N/A\n"
      "Text:\n"
      "First line\n"
      "Second line\n"
      "\n\n---\n\n"
      "Title: Missing URL\n"
      "Highlights: ignored\n"
      "\n\n---\n\n"
      "URL:   https://spaced.example  \n"
      "Title:  Spaced Title  \n"
      "Highlights:   Inline content  \n";
  const std::vector<websearch::Result> expected = {
      result("https://effect.website", "Effect", "Effect documentation", 1784937600000.0),
      result("https://example.com", std::nullopt, "First line\nSecond line"),
      result("https://spaced.example", "Spaced Title", "Inline content"),
  };
  CHECK(parseExaResults(fixture) == expected);
  CHECK(parseExaResults("").empty());
  CHECK(parseExaResults("Title: No URL").empty());

  // A label's `\s*` may cross a newline before its captured line.
  const auto wrapped = parseExaResults("URL:\nhttps://after.example");
  REQUIRE(wrapped.size() == 1);
  CHECK(wrapped.front().url == "https://after.example");
  const auto two = parseExaResults("URL: \nURL: https://two.example");
  REQUIRE(two.size() == 1);
  CHECK(two.front().url == "URL: https://two.example");
}

TEST_CASE("WebSearchFirecrawl builds headers and decodes its JSON payload leniently", "[websearch-providers]") {
  CHECK(FIRECRAWL_ENDPOINT == "https://mcp.firecrawl.dev/v2/mcp");
  CHECK(firecrawlArguments("effect typescript") == Json{{"query", "effect typescript"}, {"limit", 8}});

  const auto keyless = firecrawlHeaders(APP, std::nullopt);
  CHECK(keyless == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"}});
  const auto keyed = firecrawlHeaders(APP, keyCredential("fire-secret"));
  CHECK(keyed == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"},
                                                   {"Authorization", "Bearer fire-secret"}});
  CHECK(firecrawlHeaders(APP, externalCredential()) == keyless);

  const std::string fixture = R"({"data":{"web":[)"
                              R"({"url":"https://effect.website","title":"Effect","description":"Effect documentation","position":1},)"
                              R"({"url":"https://empty.example","title":null,"description":""},)"
                              R"({"url":"https://blank.example","title":"   ","description":"   "})"
                              R"(]}})";
  const std::vector<websearch::Result> expected = {
      result("https://effect.website", "Effect", "Effect documentation"),
      result("https://empty.example"),
      result("https://blank.example", "   ", "   "),
  };
  CHECK(parseFirecrawlResults(fixture) == expected);

  // Option decoding turns any shape mismatch into an empty result list.
  CHECK(parseFirecrawlResults("not json").empty());
  CHECK(parseFirecrawlResults(R"({"data":{}})").empty());
  CHECK(parseFirecrawlResults(R"({"data":{"web":[{"title":"no url"}]}})").empty());
  CHECK(parseFirecrawlResults(R"({"data":{"web":[{"url":"https://x","title":1}]}})").empty());
  CHECK(parseFirecrawlResults(R"({"data":{"web":[{"url":"https://x","description":1}]}})").empty());
  CHECK(parseFirecrawlResults(R"({"data":{"web":[]}})").empty());
}

TEST_CASE("WebSearchPerplexity builds request details and decodes results", "[websearch-providers]") {
  CHECK(PERPLEXITY_ENDPOINT == "https://api.perplexity.ai/search");
  CHECK(perplexityBody("effect typescript") == Json{{"query", "effect typescript"}, {"max_results", 8}});

  const auto keyless = perplexityHeaders(APP, std::nullopt);
  CHECK(keyless == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"},
                                                     {"X-Pplx-Integration", "opencode/test"}});
  const auto keyed = perplexityHeaders(APP, keyCredential("perplexity-secret"));
  CHECK(keyed.at("Authorization") == "Bearer perplexity-secret");
  CHECK(keyed.at("X-Pplx-Integration") == "opencode/test");

  const std::string fixture = R"({"id":"search_1","results":[)"
                              R"({"url":"https://effect.website","title":"Effect","snippet":"Effect documentation","date":"2026-07-25","last_updated":"2026-07-26"},)"
                              R"({"url":"https://effect.website/docs","title":"Effect Docs","snippet":"Getting started","last_updated":"2026-07-26"},)"
                              R"({"url":"https://null.example","title":"Null","snippet":"","date":null},)"
                              R"({"url":"https://bad-date.example","title":"Bad","snippet":"x","date":"not a date"})"
                              R"(]})";
  const std::vector<websearch::Result> expected = {
      result("https://effect.website", "Effect", "Effect documentation", 1784937600000.0),
      result("https://effect.website/docs", "Effect Docs", "Getting started"),
      result("https://null.example", "Null"),
      result("https://bad-date.example", "Bad", "x"),
  };
  CHECK(parsePerplexityResults(fixture) == expected);

  CHECK_THROWS_AS(parsePerplexityResults("not json"), DecodeFailure);
  CHECK_THROWS_AS(parsePerplexityResults(R"({})"), DecodeFailure);
  CHECK_THROWS_AS(parsePerplexityResults(R"({"results":{}})"), DecodeFailure);
  CHECK_THROWS_AS(parsePerplexityResults(R"({"results":[{"url":"https://x","title":"t"}]})"), DecodeFailure);
  CHECK_THROWS_AS(parsePerplexityResults(R"({"results":[{"url":"https://x","title":"t","snippet":1}]})"),
                  DecodeFailure);
  CHECK_THROWS_AS(parsePerplexityResults(R"({"results":[{"url":"https://x","title":"t","snippet":"s","date":1}]})"),
                  DecodeFailure);
}

TEST_CASE("WebSearchTavily builds keyless and keyed request details", "[websearch-providers]") {
  CHECK(TAVILY_ENDPOINT == "https://api.tavily.com/search");
  CHECK(tavilyBody("effect typescript") == Json{{"query", "effect typescript"},
                                                {"search_depth", "basic"},
                                                {"chunks_per_source", 3},
                                                {"max_results", 8}});

  const auto keyless = tavilyHeaders(APP, std::nullopt);
  CHECK(keyless == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"},
                                                     {"X-Client-Name", "opencode2"},
                                                     {"X-Tavily-Access-Mode", "keyless"}});
  const auto keyed = tavilyHeaders(APP, keyCredential("tavily-secret"));
  CHECK(keyed == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"},
                                                   {"X-Client-Name", "opencode2"},
                                                   {"Authorization", "Bearer tavily-secret"}});
  CHECK(tavilyHeaders(APP, externalCredential()) == keyless);

  const std::string fixture = R"({"query":"effect typescript","results":[)"
                              R"({"url":"https://effect.website","title":"Effect","content":"Effect documentation","score":0.99},)"
                              R"({"url":"https://empty.example","title":"","content":""})"
                              R"(]})";
  const std::vector<websearch::Result> expected = {
      result("https://effect.website", "Effect", "Effect documentation"),
      result("https://empty.example", ""),
  };
  CHECK(parseTavilyResults(fixture) == expected);

  CHECK_THROWS_AS(parseTavilyResults("not json"), DecodeFailure);
  CHECK_THROWS_AS(parseTavilyResults(R"({})"), DecodeFailure);
  CHECK_THROWS_AS(parseTavilyResults(R"({"results":[{"url":"https://x","title":"t"}]})"), DecodeFailure);
  CHECK_THROWS_AS(parseTavilyResults(R"({"results":[{"url":"https://x","title":1,"content":"c"}]})"), DecodeFailure);
}

TEST_CASE("WebSearchParallel builds MCP arguments and decodes structured results", "[websearch-providers]") {
  CHECK(PARALLEL_ENDPOINT == "https://search.parallel.ai/mcp");
  CHECK(parallelArguments("effect layers") ==
        Json{{"objective", "effect layers"}, {"search_queries", Json::array({"effect layers"})}});

  const auto keyless = parallelHeaders(APP, std::nullopt);
  CHECK(keyless == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"}});
  const auto keyed = parallelHeaders(APP, keyCredential("parallel-secret"));
  CHECK(keyed.at("Authorization") == "Bearer parallel-secret");

  const Json fixture = Json::parse(R"({
    "content": [{"type": "text", "text": "search results"}],
    "structuredContent": {
      "search_id": "search_1",
      "results": [
        {"url": "https://effect.website", "title": "Effect", "publish_date": null, "excerpts": ["Effect documentation"]},
        {"url": "https://multi.example", "title": null, "publish_date": "2026-07-25", "excerpts": ["one", "two"]},
        {"url": "https://empty.example", "excerpts": [], "publish_date": ""}
      ],
      "warnings": null,
      "usage": [{"name": "sku_search", "count": 1}],
      "session_id": "ses_parallel"
    }
  })");
  const std::vector<websearch::Result> expected = {
      result("https://effect.website", "Effect", "Effect documentation"),
      result("https://multi.example", std::nullopt, "one\n\ntwo", 1784937600000.0),
      result("https://empty.example"),
  };
  CHECK(parseParallelResult(fixture) == expected);

  const Json base = Json{{"content", Json::array({Json{{"type", "text"}, {"text", "ok"}}})},
                         {"structuredContent", Json{{"results", Json::array()}}}};
  CHECK(parseParallelResult(base).empty());

  CHECK_THROWS_AS(parseParallelResult(Json::array()), DecodeFailure);
  CHECK_THROWS_AS(parseParallelResult(Json{{"structuredContent", Json{{"results", Json::array()}}}}), DecodeFailure);
  CHECK_THROWS_AS(parseParallelResult(Json{{"content", Json::array({Json{{"type", "image"}, {"text", "x"}}})},
                                           {"structuredContent", Json{{"results", Json::array()}}}}),
                  DecodeFailure);
  CHECK_THROWS_AS(parseParallelResult(Json{{"content", Json::array({Json{{"type", "text"}}})},
                                           {"structuredContent", Json{{"results", Json::array()}}}}),
                  DecodeFailure);
  CHECK_THROWS_AS(parseParallelResult(Json{{"content", Json::array()},
                                           {"structuredContent", Json{{"results", Json::array({Json{{"url", "https://x"},
                                                                                                    {"title", 1},
                                                                                                    {"excerpts", Json::array()}}})}}}}),
                  DecodeFailure);
  CHECK_THROWS_AS(parseParallelResult(Json{{"content", Json::array()},
                                           {"structuredContent", Json{{"results", Json::array({Json{{"url", "https://x"},
                                                                                                    {"excerpts", "no"}}})}}}}),
                  DecodeFailure);
}

TEST_CASE("WebSearchTinyFish builds MCP handshake and decodes results", "[websearch-providers]") {
  CHECK(TINYFISH_ENDPOINT == "https://agent.tinyfish.ai/mcp");
  CHECK(TINYFISH_MISSING_SESSION == "TinyFish MCP initialize did not return an Mcp-Session-Id header");
  CHECK(tinyfishArguments("effect typescript") == Json{{"query", "effect typescript"}});

  CHECK(tinyfishInitializeBody() ==
        Json{{"jsonrpc", "2.0"},
             {"id", 1},
             {"method", "initialize"},
             {"params", Json{{"protocolVersion", "2025-06-18"},
                             {"capabilities", Json::object()},
                             {"clientInfo", Json{{"name", "opencode"}, {"version", "1.0"}}}}}});
  CHECK(tinyfishInitializedBody() == Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});

  const auto keyless = tinyfishHeaders(APP, std::nullopt);
  CHECK(keyless == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"},
                                                     {"X-TinyFish-Access-Mode", "keyless"}});
  const auto keyed = tinyfishHeaders(APP, keyCredential("tinyfish-secret"));
  CHECK(keyed == std::map<std::string, std::string>{{"User-Agent", "opencode/unknown/test/opencode"},
                                                   {"X-API-Key", "tinyfish-secret"}});
  const auto session = tinyfishHeaders(APP, keyCredential("tinyfish-secret"), std::string("ses_tinyfish"));
  CHECK(session.at("Mcp-Session-Id") == "ses_tinyfish");
  CHECK(session.at("X-API-Key") == "tinyfish-secret");

  const std::string fixture = R"({"query":"effect typescript","results":[)"
                              R"({"position":1,"site_name":"effect.website","snippet":"Effect documentation","title":"Effect","url":"https://effect.website"})"
                              R"(],"total_results":1,"page":0})";
  CHECK(parseTinyfishResults(fixture) ==
        std::vector<websearch::Result>{result("https://effect.website", "Effect", "Effect documentation")});

  CHECK(parseTinyfishResults(R"({"results":[{"url":"https://x","title":"T","snippet":""}]})") ==
        std::vector<websearch::Result>{result("https://x", "T")});

  // Option decoding turns any shape mismatch into an empty result list.
  CHECK(parseTinyfishResults("not json").empty());
  CHECK(parseTinyfishResults(R"({"results":{}})").empty());
  CHECK(parseTinyfishResults(R"({"results":[{"url":"https://x","title":"T"}]})").empty());
  CHECK(parseTinyfishResults(R"({"results":[{"url":"https://x","title":1,"snippet":"s"}]})").empty());
}
