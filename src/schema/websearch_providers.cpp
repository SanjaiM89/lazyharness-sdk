#include "schema/websearch_providers.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "schema/go_refusal.hpp"
#include "util/url.hpp"

namespace lazycode::schema::websearch_providers {

namespace {

bool jsSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

std::string trim(std::string_view value) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end && jsSpace(value[begin])) ++begin;
  while (end > begin && jsSpace(value[end - 1])) --end;
  return std::string(value.substr(begin, end - begin));
}

[[noreturn]] void fail(std::string path, std::string message) {
  throw DecodeFailure{DecodeError{{Issue{std::move(path), std::move(message)}}}};
}

std::optional<std::string> keyValue(const std::optional<credential::Value> &value) {
  if (!value || !std::holds_alternative<credential::Key>(*value)) return std::nullopt;
  return std::get<credential::Key>(*value).key;
}

// Mirrors `^label:\s*(.+)$` with the m flag.
std::optional<std::string> matchLabel(std::string_view block, std::string_view label) {
  const std::string prefix = std::string(label) + ":";
  size_t pos = 0;
  while (true) {
    if (pos + prefix.size() <= block.size() && block.compare(pos, prefix.size(), prefix) == 0) {
      size_t index = pos + prefix.size();
      while (index < block.size() && jsSpace(block[index])) ++index;
      const size_t start = index;
      while (index < block.size() && block[index] != '\n' && block[index] != '\r') ++index;
      if (index > start) return trim(block.substr(start, index - start));
    }
    const size_t newline = block.find_first_of("\r\n", pos);
    if (newline == std::string_view::npos) break;
    if (block[newline] == '\r' && newline + 1 < block.size() && block[newline + 1] == '\n') {
      pos = newline + 2;
    } else {
      pos = newline + 1;
    }
  }
  return std::nullopt;
}

// Mirrors `^(?:Highlights|Text):\s*\n?([\s\S]*)$` with the m flag.
std::optional<std::string> matchContent(std::string_view block) {
  constexpr std::string_view highlights = "Highlights:";
  constexpr std::string_view text = "Text:";
  size_t pos = 0;
  while (true) {
    std::string_view prefix;
    if (pos + highlights.size() <= block.size() && block.compare(pos, highlights.size(), highlights) == 0) {
      prefix = highlights;
    } else if (pos + text.size() <= block.size() && block.compare(pos, text.size(), text) == 0) {
      prefix = text;
    }
    if (!prefix.empty()) {
      size_t index = pos + prefix.size();
      while (index < block.size() && jsSpace(block[index])) ++index;
      return trim(block.substr(index));
    }
    const size_t newline = block.find_first_of("\r\n", pos);
    if (newline == std::string_view::npos) break;
    if (block[newline] == '\r' && newline + 1 < block.size() && block[newline + 1] == '\n') {
      pos = newline + 2;
    } else {
      pos = newline + 1;
    }
  }
  return std::nullopt;
}

std::optional<double> parsePublished(const std::optional<std::string> &text) {
  if (!text || text->empty()) return std::nullopt;
  const auto parsed = go_refusal::parseDate(*text);
  if (!parsed) return std::nullopt;
  return static_cast<double>(*parsed);
}

Json parseJsonValue(std::string_view body) {
  Json value = Json::parse(body.begin(), body.end(), nullptr, false);
  if (value.is_discarded()) fail("", "invalid JSON");
  return value;
}

const Json *requiredField(const Json &object, std::string_view key, std::string path) {
  if (!object.is_object()) fail(path, "expected object");
  const auto found = object.find(std::string(key));
  if (found == object.end()) fail(std::string(key), "missing required property");
  return &*found;
}

std::string requiredString(const Json &object, std::string_view key, const std::string &prefix = "") {
  const Json &value = *requiredField(object, key, prefix);
  if (!value.is_string()) fail(prefix + std::string(key), "expected string");
  return value.get<std::string>();
}

std::optional<std::string> optionalNullableString(const Json &object, std::string_view key, bool &valid) {
  if (!object.is_object()) {
    valid = false;
    return std::nullopt;
  }
  const auto found = object.find(std::string(key));
  if (found == object.end() || found->is_null()) return std::nullopt;
  if (!found->is_string()) {
    valid = false;
    return std::nullopt;
  }
  return found->get<std::string>();
}

std::vector<websearch::Result> decodeFirecrawl(const Json &value) {
  if (!value.is_object()) return {};
  const auto data = value.find("data");
  if (data == value.end() || !data->is_object()) return {};
  const auto web = data->find("web");
  if (web == data->end() || !web->is_array()) return {};

  std::vector<websearch::Result> out;
  for (const Json &item : *web) {
    if (!item.is_object()) return {};
    const auto url = item.find("url");
    if (url == item.end() || !url->is_string()) return {};
    websearch::Result result;
    result.url = url->get<std::string>();

    bool valid = true;
    const auto title = optionalNullableString(item, "title", valid);
    if (!valid) return {};
    if (title && !title->empty()) result.title = *title;
    const auto description = optionalNullableString(item, "description", valid);
    if (!valid) return {};
    if (description && !description->empty()) result.content = *description;
    out.push_back(std::move(result));
  }
  return out;
}

std::vector<websearch::Result> decodeTinyfish(const Json &value) {
  if (!value.is_object()) return {};
  const auto results = value.find("results");
  if (results == value.end() || !results->is_array()) return {};
  std::vector<websearch::Result> out;
  for (const Json &item : *results) {
    if (!item.is_object()) return {};
    const auto url = item.find("url");
    const auto title = item.find("title");
    const auto snippet = item.find("snippet");
    if (url == item.end() || !url->is_string()) return {};
    if (title == item.end() || !title->is_string()) return {};
    if (snippet == item.end() || !snippet->is_string()) return {};
    websearch::Result result;
    result.url = url->get<std::string>();
    result.title = title->get<std::string>();
    const std::string text = snippet->get<std::string>();
    if (!text.empty()) result.content = text;
    out.push_back(std::move(result));
  }
  return out;
}

}  // namespace

const std::vector<Definition> &definitions() {
  static const std::vector<Definition> value = {
      {"exa", "Exa", "EXA_API_KEY", false},
      {"firecrawl", "Firecrawl", "FIRECRAWL_API_KEY", false},
      {"parallel", "Parallel", "PARALLEL_API_KEY", false},
      {"perplexity", "Perplexity", "PERPLEXITY_API_KEY", true},
      {"tavily", "Tavily", "TAVILY_API_KEY", false},
      {"tinyfish", "TinyFish", "TINYFISH_API_KEY", false},
  };
  return value;
}

bool isKey(const std::optional<credential::Value> &value) {
  const auto key = keyValue(value);
  return key && !key->empty();
}

std::string requiresKeyMessage(std::string_view name) {
  return "Connect " + std::string(name) + " with an API key to use web search";
}

// --- Exa ---------------------------------------------------------------

std::string exaUrl(const std::optional<credential::Value> &credential) {
  const auto url = util::Url::parse(EXA_ENDPOINT);
  if (!url) return std::string(EXA_ENDPOINT);
  util::Url out = *url;
  if (const auto key = keyValue(credential)) out.setSearchParam("exaApiKey", *key);
  return out.href();
}

Json exaArguments(std::string_view query) {
  return Json{{"query", std::string(query)}, {"numResults", 8}};
}

std::vector<websearch::Result> parseExaResults(std::string_view text) {
  constexpr std::string_view delimiter = "\n\n---\n\n";
  std::vector<websearch::Result> out;
  size_t start = 0;
  while (true) {
    const size_t end = text.find(delimiter, start);
    const std::string_view block =
        end == std::string_view::npos ? text.substr(start) : text.substr(start, end - start);

    const auto url = matchLabel(block, "URL");
    if (url && !url->empty()) {
      websearch::Result result;
      result.url = *url;
      const auto title = matchLabel(block, "Title");
      if (title && !title->empty() && *title != "N/A") result.title = *title;
      const auto publishedText = matchLabel(block, "Published");
      if (publishedText && *publishedText != "N/A") {
        result.time.published = parsePublished(publishedText);
      }
      const auto content = matchContent(block);
      if (content && !content->empty()) result.content = *content;
      out.push_back(std::move(result));
    }

    if (end == std::string_view::npos) break;
    start = end + delimiter.size();
  }
  return out;
}

// --- Firecrawl ---------------------------------------------------------

Json firecrawlArguments(std::string_view query) {
  return Json{{"query", std::string(query)}, {"limit", 8}};
}

std::map<std::string, std::string> firecrawlHeaders(const util::app::Info &app,
                                                    const std::optional<credential::Value> &credential) {
  std::map<std::string, std::string> headers{{"User-Agent", util::app::useragent(app)}};
  if (const auto key = keyValue(credential)) headers["Authorization"] = "Bearer " + *key;
  return headers;
}

std::vector<websearch::Result> parseFirecrawlResults(std::string_view text) {
  Json parsed = Json::parse(text.begin(), text.end(), nullptr, false);
  if (parsed.is_discarded()) return {};
  return decodeFirecrawl(parsed);
}

// --- Perplexity --------------------------------------------------------

Json perplexityBody(std::string_view query) {
  return Json{{"query", std::string(query)}, {"max_results", 8}};
}

std::map<std::string, std::string> perplexityHeaders(const util::app::Info &app,
                                                     const std::optional<credential::Value> &credential) {
  std::map<std::string, std::string> headers{
      {"User-Agent", util::app::useragent(app)},
      {"X-Pplx-Integration", "opencode/" + app.version},
  };
  if (const auto key = keyValue(credential)) headers["Authorization"] = "Bearer " + *key;
  return headers;
}

std::vector<websearch::Result> parsePerplexityJson(const Json &value) {
  if (!value.is_object()) fail("", "expected object");
  const Json &results = *requiredField(value, "results", "");
  if (!results.is_array()) fail("results", "expected array");
  std::vector<websearch::Result> out;
  for (size_t index = 0; index < results.size(); ++index) {
    const Json &item = results[index];
    const std::string prefix = "results." + std::to_string(index) + ".";
    if (!item.is_object()) fail(prefix, "expected object");
    websearch::Result result;
    result.title = requiredString(item, "title", prefix);
    result.url = requiredString(item, "url", prefix);
    const std::string snippet = requiredString(item, "snippet", prefix);
    if (!snippet.empty()) result.content = snippet;
    bool valid = true;
    const auto date = optionalNullableString(item, "date", valid);
    if (!valid) fail(prefix + "date", "expected string or null");
    if (date) result.time.published = parsePublished(date);
    out.push_back(std::move(result));
  }
  return out;
}

std::vector<websearch::Result> parsePerplexityResults(std::string_view body) {
  return parsePerplexityJson(parseJsonValue(body));
}

// --- Tavily ------------------------------------------------------------

Json tavilyBody(std::string_view query) {
  return Json{{"query", std::string(query)},
              {"search_depth", "basic"},
              {"chunks_per_source", 3},
              {"max_results", 8}};
}

std::map<std::string, std::string> tavilyHeaders(const util::app::Info &app,
                                                 const std::optional<credential::Value> &credential) {
  std::map<std::string, std::string> headers{
      {"User-Agent", util::app::useragent(app)},
      {"X-Client-Name", "opencode2"},
  };
  if (const auto key = keyValue(credential)) {
    headers["Authorization"] = "Bearer " + *key;
  } else {
    headers["X-Tavily-Access-Mode"] = "keyless";
  }
  return headers;
}

std::vector<websearch::Result> parseTavilyJson(const Json &value) {
  if (!value.is_object()) fail("", "expected object");
  const Json &results = *requiredField(value, "results", "");
  if (!results.is_array()) fail("results", "expected array");
  std::vector<websearch::Result> out;
  for (size_t index = 0; index < results.size(); ++index) {
    const Json &item = results[index];
    const std::string prefix = "results." + std::to_string(index) + ".";
    if (!item.is_object()) fail(prefix, "expected object");
    websearch::Result result;
    result.title = requiredString(item, "title", prefix);
    result.url = requiredString(item, "url", prefix);
    const std::string content = requiredString(item, "content", prefix);
    if (!content.empty()) result.content = content;
    out.push_back(std::move(result));
  }
  return out;
}

std::vector<websearch::Result> parseTavilyResults(std::string_view body) {
  return parseTavilyJson(parseJsonValue(body));
}

// --- Parallel ----------------------------------------------------------

Json parallelArguments(std::string_view query) {
  return Json{{"objective", std::string(query)}, {"search_queries", Json::array({std::string(query)})}};
}

std::map<std::string, std::string> parallelHeaders(const util::app::Info &app,
                                                   const std::optional<credential::Value> &credential) {
  std::map<std::string, std::string> headers{{"User-Agent", util::app::useragent(app)}};
  if (const auto key = keyValue(credential)) headers["Authorization"] = "Bearer " + *key;
  return headers;
}

std::vector<websearch::Result> parseParallelResult(const Json &result) {
  if (!result.is_object()) fail("", "expected object");

  const Json &content = *requiredField(result, "content", "");
  if (!content.is_array()) fail("content", "expected array");
  for (size_t index = 0; index < content.size(); ++index) {
    const Json &entry = content[index];
    const std::string prefix = "content." + std::to_string(index) + ".";
    if (!entry.is_object()) fail("content." + std::to_string(index), "expected object");
    const std::string type = requiredString(entry, "type", prefix);
    if (type != "text") fail(prefix + "type", "expected text");
    (void)requiredString(entry, "text", prefix);
  }

  const Json &structured = *requiredField(result, "structuredContent", "");
  if (!structured.is_object()) fail("structuredContent", "expected object");
  const Json &results = *requiredField(structured, "results", "structuredContent.");
  if (!results.is_array()) fail("structuredContent.results", "expected array");

  std::vector<websearch::Result> out;
  for (size_t index = 0; index < results.size(); ++index) {
    const Json &item = results[index];
    const std::string prefix = "structuredContent.results." + std::to_string(index) + ".";
    if (!item.is_object()) fail("structuredContent.results." + std::to_string(index), "expected object");
    websearch::Result entry;
    entry.url = requiredString(item, "url", prefix);

    bool valid = true;
    const auto title = optionalNullableString(item, "title", valid);
    if (!valid) fail(prefix + "title", "expected string or null");
    if (title && !title->empty()) entry.title = *title;

    const auto published = optionalNullableString(item, "publish_date", valid);
    if (!valid) fail(prefix + "publish_date", "expected string or null");
    if (published) entry.time.published = parsePublished(published);

    const Json &excerpts = *requiredField(item, "excerpts", prefix);
    if (!excerpts.is_array()) fail(prefix + "excerpts", "expected array");
    std::string content;
    for (size_t excerptIndex = 0; excerptIndex < excerpts.size(); ++excerptIndex) {
      const Json &excerpt = excerpts[excerptIndex];
      if (!excerpt.is_string()) {
        fail(prefix + "excerpts." + std::to_string(excerptIndex), "expected string");
      }
      if (excerptIndex != 0) content += "\n\n";
      content += excerpt.get<std::string>();
    }
    if (!excerpts.empty()) entry.content = content;
    out.push_back(std::move(entry));
  }
  return out;
}

// --- TinyFish ----------------------------------------------------------

Json tinyfishInitializeBody() {
  return Json{
      {"jsonrpc", "2.0"},
      {"id", 1},
      {"method", "initialize"},
      {"params", Json{{"protocolVersion", "2025-06-18"},
                      {"capabilities", Json::object()},
                      {"clientInfo", Json{{"name", "opencode"}, {"version", "1.0"}}}}},
  };
}

Json tinyfishInitializedBody() {
  return Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}};
}

Json tinyfishArguments(std::string_view query) { return Json{{"query", std::string(query)}}; }

std::map<std::string, std::string> tinyfishHeaders(const util::app::Info &app,
                                                   const std::optional<credential::Value> &credential,
                                                   const std::optional<std::string> &session) {
  std::map<std::string, std::string> headers{{"User-Agent", util::app::useragent(app)}};
  if (const auto key = keyValue(credential)) {
    headers["X-API-Key"] = *key;
  } else {
    headers["X-TinyFish-Access-Mode"] = "keyless";
  }
  if (session) headers["Mcp-Session-Id"] = *session;
  return headers;
}

std::vector<websearch::Result> parseTinyfishResults(std::string_view text) {
  Json parsed = Json::parse(text.begin(), text.end(), nullptr, false);
  if (parsed.is_discarded()) return {};
  return decodeTinyfish(parsed);
}

}  // namespace lazycode::schema::websearch_providers
