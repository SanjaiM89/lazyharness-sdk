#include <catch2/catch_test_macros.hpp>

#include <string>

#include "util/config_markdown.hpp"

using namespace lazycode::util::config_markdown;

namespace {

std::string trim(const std::string &value) {
  const auto start = value.find_first_not_of(" \t\r\n");
  if (start == std::string::npos) return "";
  const auto end = value.find_last_not_of(" \t\r\n");
  return value.substr(start, end - start + 1);
}

const std::string invalidYaml =
    "---\n"
    "description: Use when the user needs to crawl pages. Keywords: crawl, scrape\n"
    "---\n"
    "body";

}  // namespace

TEST_CASE("recovers unquoted-colon frontmatter via the sanitize fallback", "[config-markdown]") {
  const auto parsed = parse(invalidYaml);
  REQUIRE(parsed.data.at("description") == "Use when the user needs to crawl pages. Keywords: crawl, scrape");
  REQUIRE(trim(parsed.content) == "body");
}

TEST_CASE("recovers a frontmatter value that starts with a bracketed tag", "[config-markdown]") {
  const auto parsed = parse("---\ndescription: [Team] Does a thing\ntools: [read, edit]\n---\nbody");
  REQUIRE(parsed.data.at("description") == "[Team] Does a thing");
  REQUIRE(parsed.data.at("tools") == nlohmann::json::array({"read", "edit"}));
}

TEST_CASE("repairs values under hyphenated and dotted keys", "[config-markdown]") {
  const auto parsed =
      parse("---\nname: git-review\nargument-hint: [file:line] target\ntools.read: Read files. Scope: src\n---\nbody");
  REQUIRE(parsed.data.at("argument-hint") == "[file:line] target");
  REQUIRE(parsed.data.at("tools.read") == "Read files. Scope: src");
  REQUIRE(trim(parsed.content) == "body");
}

TEST_CASE("preserves flow mappings and flow sequences when repairing another field", "[config-markdown]") {
  const auto parsed = parse(
      "---\n"
      "description: Review changes. Keywords: review, audit\n"
      "model: { providerID: example, model: chat, variant: high }\n"
      "tools: { edit: false }\n"
      "metadata: { \"opencode/autoinvoke\": false }\n"
      "permissions: [{ action: edit, resource: \"*\", effect: deny }]\n"
      "---\n"
      "body");
  REQUIRE(parsed.data.at("description") == "Review changes. Keywords: review, audit");
  REQUIRE(parsed.data.at("model") ==
          nlohmann::json({{"providerID", "example"}, {"model", "chat"}, {"variant", "high"}}));
  REQUIRE(parsed.data.at("tools") == nlohmann::json({{"edit", false}}));
  REQUIRE(parsed.data.at("metadata") == nlohmann::json({{"opencode/autoinvoke", false}}));
  REQUIRE(parsed.data.at("permissions") == nlohmann::json::array(
                                                {nlohmann::json({{"action", "edit"}, {"resource", "*"}, {"effect", "deny"}})}));
  REQUIRE(trim(parsed.content) == "body");
}

TEST_CASE("preserves nested flow collections, quoted delimiters, and inline comments during repair",
          "[config-markdown]") {
  const auto parsed = parse(
      "---\n"
      "description: Review changes. Keywords: review, audit\n"
      "nested: [[read], [edit]]\n"
      "tools: [read, edit] # comment: with colon\n"
      "quoted: [\"a]b\", 'c''}d', don't]\n"
      "---\n"
      "body");
  REQUIRE(parsed.data.at("description") == "Review changes. Keywords: review, audit");
  REQUIRE(parsed.data.at("nested") == nlohmann::json::array({nlohmann::json::array({"read"}), nlohmann::json::array({"edit"})}));
  REQUIRE(parsed.data.at("tools") == nlohmann::json::array({"read", "edit"}));
  REQUIRE(parsed.data.at("quoted") == nlohmann::json::array({"a]b", "c'}d", "don't"}));
}

TEST_CASE("preserves multi-line flow collections while repairing fields before and after", "[config-markdown]") {
  const auto parsed = parse(
      "---\n"
      "description: Review changes. Keywords: review, audit\n"
      "model: { providerID: example, # note: don't close } here\n"
      "  model: chat,\n"
      "  variant: high\n"
      "} # trailing: comment\n"
      "permissions: [{ action: edit,\n"
      "resource: \"*\",\n"
      "effect: deny }]\n"
      "note: Remember: check tests\n"
      "---\n"
      "body");
  REQUIRE(parsed.data.at("description") == "Review changes. Keywords: review, audit");
  REQUIRE(parsed.data.at("model") ==
          nlohmann::json({{"providerID", "example"}, {"model", "chat"}, {"variant", "high"}}));
  REQUIRE(parsed.data.at("permissions") == nlohmann::json::array(
                                                {nlohmann::json({{"action", "edit"}, {"resource", "*"}, {"effect", "deny"}})}));
  REQUIRE(parsed.data.at("note") == "Remember: check tests");
}

TEST_CASE("recovers leading bracketed and braced tags with colons or apostrophes", "[config-markdown]") {
  const auto parsed = parse(
      "---\n"
      "description: [Team: Core] Does a thing\n"
      "summary: {Team} Review changes\n"
      "owner: [User's] Follow up\n"
      "model: { providerID: example, model: chat }\n"
      "---\n"
      "body");
  REQUIRE(parsed.data.at("description") == "[Team: Core] Does a thing");
  REQUIRE(parsed.data.at("summary") == "{Team} Review changes");
  REQUIRE(parsed.data.at("owner") == "[User's] Follow up");
  REQUIRE(parsed.data.at("model") == nlohmann::json({{"providerID", "example"}, {"model", "chat"}}));
}

TEST_CASE("preserves flow collections with CRLF line endings during repair", "[config-markdown]") {
  const auto parsed = parse(
      "---\r\n"
      "description: Review changes. Keywords: review, audit\r\n"
      "model: { providerID: example, model: chat }\r\n"
      "---\r\n"
      "body");
  REQUIRE(parsed.data.at("description") == "Review changes. Keywords: review, audit");
  REQUIRE(parsed.data.at("model") == nlohmann::json({{"providerID", "example"}, {"model", "chat"}}));
}

TEST_CASE("keeps block scalar headers with commented colons during repair", "[config-markdown]") {
  const auto parsed = parse(
      "---\n"
      "description: Review changes. Keywords: review, audit\n"
      "prompt: |- # see: docs\n"
      "  Review carefully.\n"
      "---\n"
      "body");
  REQUIRE(parsed.data.at("description") == "Review changes. Keywords: review, audit");
  REQUIRE(parsed.data.at("prompt") == "Review carefully.");
}

TEST_CASE("still throws on unclosed or mismatched flow collections", "[config-markdown]") {
  REQUIRE_THROWS(parse("---\nmodel: { providerID: example\n---\nbody"));
  REQUIRE_THROWS(parse("---\ndescription: [Tag} text\n---\nbody"));
}

TEST_CASE("recovers the same content again after a previous failed parse", "[config-markdown]") {
  REQUIRE_THROWS(parse("---\ndescription: [unclosed\n---\nbody"));
  const auto parsed = parse(invalidYaml);
  REQUIRE(parsed.data.at("description") == "Use when the user needs to crawl pages. Keywords: crawl, scrape");
}

TEST_CASE("keeps throwing for the same unparseable content on every call", "[config-markdown]") {
  const std::string input = "---\ndescription: [unclosed\n---\nbody";
  REQUIRE_THROWS(parse(input));
  REQUIRE_THROWS(parse(input));
}

TEST_CASE("parses plain content without frontmatter", "[config-markdown]") {
  const auto parsed = parse("just body");
  REQUIRE(parsed.content == "just body");
  REQUIRE(parsed.data == nlohmann::json::object());
}

TEST_CASE("parses nested block mappings and sequences", "[config-markdown]") {
  const auto parsed = parse(
      "---\n"
      "name: deploy\n"
      "metadata:\n"
      "  opencode/autoinvoke: false\n"
      "  nested:\n"
      "    key: value\n"
      "skills:\n"
      "  - first\n"
      "  - second\n"
      "steps:\n"
      "- one\n"
      "- two\n"
      "entries:\n"
      "  - name: first\n"
      "    enabled: true\n"
      "  - name: second\n"
      "    enabled: false\n"
      "---\n"
      "# body");
  REQUIRE(parsed.data.at("name") == "deploy");
  REQUIRE(parsed.data.at("metadata") ==
          nlohmann::json({{"opencode/autoinvoke", false}, {"nested", {{"key", "value"}}}}));
  REQUIRE(parsed.data.at("skills") == nlohmann::json::array({"first", "second"}));
  REQUIRE(parsed.data.at("steps") == nlohmann::json::array({"one", "two"}));
  REQUIRE(parsed.data.at("entries") ==
          nlohmann::json::array({{{"name", "first"}, {"enabled", true}}, {{"name", "second"}, {"enabled", false}}}));
  REQUIRE(parsed.content == "# body");
}

TEST_CASE("block scalar content keeps the newline after the closing delimiter", "[config-markdown]") {
  const auto withoutBlank = parse("---\nname: x\n---\nbody");
  REQUIRE(withoutBlank.content == "body");
  const auto withBlank = parse("---\nname: x\n---\n\nbody");
  REQUIRE(withBlank.content == "\nbody");
  const auto crlf = parse("---\r\nname: x\r\n---\r\nbody");
  REQUIRE(crlf.content == "body");
}
