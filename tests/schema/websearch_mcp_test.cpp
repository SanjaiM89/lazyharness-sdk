#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/websearch_mcp.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::websearch_mcp;

namespace {

std::string failureMessage(const std::optional<Extracted> &extracted) {
  REQUIRE(extracted.has_value());
  REQUIRE(std::holds_alternative<Failure>(*extracted));
  return std::get<Failure>(*extracted).message;
}

Json resultValue(const std::optional<Extracted> &extracted) {
  REQUIRE(extracted.has_value());
  REQUIRE(std::holds_alternative<Json>(*extracted));
  return std::get<Json>(*extracted);
}

}  // namespace

TEST_CASE("WebSearchMcp extracts JSON-RPC responses from JSON bodies", "[websearch-mcp]") {
  CHECK(resultValue(extractResult(R"({"jsonrpc":"2.0","id":1,"result":{"ok":true}})")) ==
        Json{{"ok", true}});
  CHECK(resultValue(extractResult(R"(  {"id":7,"result":[1,2]}  )")) == Json::array({1, 2}));
  CHECK(failureMessage(extractResult(R"({"id":1,"error":{"message":"limited"}})")) == "limited");
  CHECK(failureMessage(extractResult(R"({"id":1,"error":{"code":-1}})")) == "MCP request failed");
  CHECK_FALSE(extractResult(R"({"jsonrpc":"2.0","method":"notifications/progress","params":{}})").has_value());
  CHECK_FALSE(extractResult(R"({"method":"tools/call","id":1,"result":{}})").has_value());
  CHECK_FALSE(extractResult(R"({"id":1})").has_value());
  CHECK_FALSE(extractResult("[]").has_value());
  CHECK_FALSE(extractResult("not json").has_value());
  CHECK_FALSE(extractResult("").has_value());
}

TEST_CASE("WebSearchMcp extracts JSON-RPC responses from SSE streams", "[websearch-mcp]") {
  const std::string response = R"({"jsonrpc":"2.0","id":1,"result":{"content":[{"type":"text","text":"ok"}]}})";
  CHECK(resultValue(extractResult("event: message\ndata: " + response + "\n\n")) ==
        Json{{"content", Json::array({Json{{"type", "text"}, {"text", "ok"}}})}});

  // A notification or request before the response is skipped.
  const std::string stream =
      "event: message\ndata: {\"jsonrpc\":\"2.0\",\"method\":\"notifications/message\"}\n\n"
      "event: message\ndata: {\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"ping\"}\n\n"
      "data: " + response + "\n\n";
  CHECK(resultValue(extractResult(stream)).contains("content"));

  // Some providers close the body without the final event delimiter.
  CHECK(resultValue(extractResult("data: " + response)) == resultValue(extractResult("data: " + response + "\n\n")));

  // A response split across multiple data lines is joined with newlines.
  CHECK(resultValue(extractResult("data: {\"id\":1,\ndata: \"result\":\"split\"}\n\n")) == Json("split"));
  CHECK(failureMessage(extractResult("data: {\"id\":1,\"error\":{\"message\":\"bad\"}}\n\n")) == "bad");
}

TEST_CASE("WebSearchMcp decodes tool status and builds MCP call details", "[websearch-mcp]") {
  const ToolStatus status = decodeToolStatus(Json{{"isError", true},
                                                  {"content", Json::array({Json{{"text", "first"}},
                                                                           Json{{"type", "image"}},
                                                                           Json{{"text", ""}},
                                                                           Json{{"text", "second"}}})}});
  CHECK(status.isError == true);
  REQUIRE(status.content.has_value());
  CHECK(status.content->size() == 4);
  CHECK(toolErrorMessage("search", status) == "first\nsecond");

  const ToolStatus noText = decodeToolStatus(Json{{"isError", true}, {"content", Json::array()}});
  CHECK(toolErrorMessage("search", noText) == "search returned an error");
  const ToolStatus emptyText =
      decodeToolStatus(Json{{"isError", true}, {"content", Json::array({Json{{"text", ""}}})}});
  CHECK(toolErrorMessage("search", emptyText) == "search returned an error");
  CHECK_FALSE(toolErrorMessage("search", decodeToolStatus(Json{{"isError", false}})).has_value());
  CHECK_FALSE(toolErrorMessage("search", decodeToolStatus(Json::object())).has_value());
  CHECK(decodeToolStatus(Json::object()) == ToolStatus{});

  CHECK_THROWS_AS(decodeToolStatus(Json{{"isError", "yes"}}), DecodeFailure);
  CHECK_THROWS_AS(decodeToolStatus(Json{{"content", "nope"}}), DecodeFailure);
  CHECK_THROWS_AS(decodeToolStatus(Json{{"content", Json::array({Json{{"text", 1}}})}}), DecodeFailure);
  CHECK_THROWS_AS(decodeToolStatus(Json::array()), DecodeFailure);

  CHECK(callBody("web_search_exa", Json{{"query", "effect typescript"}, {"numResults", 8}}) ==
        Json{{"jsonrpc", "2.0"},
             {"id", 1},
             {"method", "tools/call"},
             {"params", Json{{"name", "web_search_exa"},
                             {"arguments", Json{{"query", "effect typescript"}, {"numResults", 8}}}}}});

  CHECK(MAX_RESPONSE_BYTES == 262144);
  CHECK(DEFAULT_ACCEPT == "application/json, text/event-stream");
  CHECK(bodyTooLargeMessage("web_search_exa") == "web_search_exa response exceeded 262144 bytes");
  CHECK(timeoutMessage("TinyFish initialize") == "TinyFish initialize request timed out");

  const ToolError error{"limited"};
  CHECK(error.type == "WebSearchMcp.ToolError");
  CHECK(encodeValue(error) == Json{{"_tag", "WebSearchMcp.ToolError"}, {"message", "limited"}});
  CHECK(decodeValue<ToolError>(Json{{"_tag", "WebSearchMcp.ToolError"}, {"message", "limited"}}) == error);
  CHECK_FALSE(decode<ToolError>(Json{{"_tag", "Other"}, {"message", "limited"}}).hasValue());
}
