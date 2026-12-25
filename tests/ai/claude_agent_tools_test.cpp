#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>
#include <vector>

#include "ai/claude_agent/fingerprint.hpp"
#include "ai/claude_agent/prompt.hpp"
#include "ai/claude_agent/tools/names.hpp"
#include "ai/claude_agent/tools/result.hpp"

using namespace lazycode::ai::claude_agent;
using lazycode::schema::Json;

namespace {

std::string repeat(const std::string &value, int count) {
  std::string out;
  for (int index = 0; index < count; ++index) out += value;
  return out;
}

bool safeName(const std::string &value) {
  if (value.empty()) return false;
  for (const char character : value) {
    const bool ok = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
                    (character >= '0' && character <= '9') || character == '_' || character == '-';
    if (!ok) return false;
  }
  return true;
}

}  // namespace

TEST_CASE("names round-trip within Claude's limit, including names that need sanitizing", "[claude-agent-tools]") {
  const std::string longName = repeat("resource_", 15);
  const std::vector<std::string> tools = {"read", longName, longName + "b", "mcp.example/search"};
  std::set<std::string> names;
  for (const auto &tool : tools) {
    const std::string name = std::string(tools::names::PREFIX) + tools::names::shortName(tool);
    REQUIRE(name.size() <= 64);
    REQUIRE(safeName(name));
    REQUIRE(tools::names::original(name, tools) == std::optional<std::string>(tool));
    names.insert(name);
  }
  REQUIRE(names.size() == tools.size());
  REQUIRE_FALSE(tools::names::original("Bash", tools).has_value());
}

TEST_CASE("execution failures and denied permissions stay errors, and JSON stays intact", "[claude-agent-tools]") {
  const Json value = Json{{"items", Json::array({1, Json{{"enabled", true}}})}};
  REQUIRE(tools::result::convert(Json{{"type", "json"}, {"value", value}}).mcp ==
          Json{{"content", Json::array({Json{{"type", "text"}, {"text", "{\"items\":[1,{\"enabled\":true}]}"}}})},
               {"isError", false}});
  for (const auto &output :
       {Json{{"type", "error-text"}, {"value", "failed"}},
        Json{{"type", "error-json"}, {"value", Json{{"error", "failed"}}}},
        Json{{"type", "execution-denied"}, {"reason", "denied"}}}) {
    REQUIRE(tools::result::convert(output).mcp["isError"].get<bool>() == true);
  }
}

TEST_CASE("tool media remains content blocks and does not consume a newly queued user message",
          "[claude-agent-tools]") {
  using namespace prompt;
  Prompt value;
  value.push_back(tool({toolResultPart("a", "read", Json{{"type", "text"}, {"value", "first"}}),
                        toolResultPart("b", "read", Json{{"type", "text"}, {"value", "second"}})}));
  value.push_back(user("Attached media from tool result:"));
  value.back().content.push_back(filePart("image/png", FileData::base64("aW1hZ2U=")));
  value.back().content.push_back(filePart("application/pdf", FileData::base64("cGRm")));
  value.push_back(user("New instructions"));

  const auto result = tools::result::collect(value, 0);
  REQUIRE(result.end == 2);
  REQUIRE(result.results.at("a").mcp["content"] ==
          Json::array({Json{{"type", "text"}, {"text", "first"}}}));
  REQUIRE(result.results.at("b").replacement ==
          std::optional<std::vector<Json>>(std::vector<Json>{
              Json{{"type", "text"}, {"text", "second"}},
              Json{{"type", "image"},
                   {"source", Json{{"type", "base64"}, {"media_type", "image/png"}, {"data", "aW1hZ2U="}}}},
              Json{{"type", "document"},
                   {"source", Json{{"type", "base64"}, {"media_type", "application/pdf"}, {"data", "cGRm"}}}},
          }));

  const auto image = tools::result::convert(Json{
      {"type", "content"},
      {"value", Json::array({Json{{"type", "image-data"}, {"mediaType", "image/png"}, {"data", "aW1hZ2U="}},
                             Json{{"type", "file-data"},
                                  {"mediaType", "text/csv"},
                                  {"data", "YSxi"},
                                  {"filename", "data.csv"}}})},
  });
  REQUIRE(image.mcp["content"] ==
          Json::array({Json{{"type", "image"}, {"mimeType", "image/png"}, {"data", "aW1hZ2U="}},
                       Json{{"type", "text"},
                            {"text", "[data.csv (text/csv) was left out: Claude Code cannot read this file type.]"}}}));
  REQUIRE_FALSE(image.replacement.has_value());
}
