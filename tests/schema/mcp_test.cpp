#include <catch2/catch_test_macros.hpp>

#include "schema/mcp.hpp"

using namespace lazycode::schema;

TEST_CASE("decodes resource catalogs and omits absent metadata", "[mcp]") {
  const Json input = {
      {"resources", {{{"server", "docs"}, {"name", "Readme"}, {"uri", "docs://readme"}}}},
      {"templates", {{{"server", "docs"}, {"name", "File"}, {"uriTemplate", "docs://{path}"}}}},
  };
  const auto value = decode<mcp::ResourceCatalog>(input);
  REQUIRE(value.hasValue());
  REQUIRE(encode(value.value()) == input);
}

TEST_CASE("preserves text and base64 blob contents", "[mcp]") {
  const Json input = {
      {"server", "docs"},
      {"uri", "docs://readme"},
      {"contents",
       {
           {{"type", "text"}, {"uri", "docs://readme"}, {"text", "hello"}, {"mimeType", "text/plain"}},
           {{"type", "blob"}, {"uri", "docs://logo"}, {"blob", "aGVsbG8="}, {"mimeType", "image/png"}},
       }},
  };
  const auto value = decode<mcp::ResourceContent>(input);
  REQUIRE(value.hasValue());
  REQUIRE(encode(value.value()) == input);
}
