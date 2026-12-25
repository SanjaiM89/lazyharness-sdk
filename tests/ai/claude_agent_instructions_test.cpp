#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/instructions.hpp"

using namespace lazycode::ai::claude_agent::instructions;
using lazycode::ai::schema::SystemPart;
using lazycode::schema::Json;

namespace {

SystemPart part(const std::string &text, std::optional<std::map<std::string, Json>> metadata = std::nullopt) {
  return SystemPart{text, std::nullopt, std::move(metadata)};
}

std::map<std::string, Json> instructionMetadata(const Json &instructions) {
  return {{"experimental", Json{{"instructions", instructions}}}};
}

}  // namespace

TEST_CASE("ClaudeInstructions passes opencode's instructions to Claude except date and environment",
          "[claude-instructions]") {
  const std::vector<SystemPart> system = {
      part("OPENCODE-PROMPT"),
      part("JOINED-INSTRUCTIONS",
           instructionMetadata(Json::array({
               Json{{"key", "core/skill-guidance"}, {"text", "SKILLS"}},
               Json{{"key", "core/date"}, {"text", "DATE"}},
               Json{{"key", "core/environment"}, {"text", "ENVIRONMENT"}},
               Json{{"key", "core/temp-dir"}, {"text", "TEMPORARY"}},
               Json{{"key", "api/deploy-target"}, {"text", "ENTRY"}},
           }))),
      part("PLUGIN-PART"),
  };
  CHECK(fromSystem(system) == "SKILLS\n\nTEMPORARY\n\nENTRY\n\nPLUGIN-PART");
}

TEST_CASE("ClaudeInstructions treats unrelated metadata as plain system text", "[claude-instructions]") {
  CHECK(fromSystem({}) == "");
  CHECK(fromSystem({part("OPENCODE-PROMPT")}) == "");
  CHECK(fromSystem({part("OPENCODE-PROMPT"), part("PLAIN")}) == "PLAIN");

  // Metadata that does not match the instruction envelope contributes the
  // part's own text, as the upstream Option decode falls through.
  CHECK(fromSystem({part("first"), part("OTHER", std::map<std::string, Json>{{"other", Json{{"a", 1}}}})}) ==
        "OTHER");
  CHECK(fromSystem({part("first"), part("BAD", instructionMetadata(Json{{"key", "core/temp"}}))}) == "BAD");
  CHECK(fromSystem({part("first"), part("BAD-ENTRY",
                                         instructionMetadata(Json::array({Json{{"key", "core/temp"}}})))}) ==
        "BAD-ENTRY");

  // A valid empty list contributes nothing rather than falling back to the
  // part text; extra keys are ignored like Effect's Struct decoding.
  CHECK(fromSystem({part("first"), part("DROPPED", instructionMetadata(Json::array()))}) == "");
  CHECK(fromSystem({part("first"),
                    part("DROPPED", std::map<std::string, Json>{
                                        {"experimental",
                                         Json{{"instructions", Json::array()}, {"extra", true}}},
                                        {"ignored", 1}})})
        .empty());

  // Suppressed sources alone also leave no block.
  CHECK(fromSystem({part("first"),
                    part("DROPPED", instructionMetadata(Json::array({
                                        Json{{"key", "core/date"}, {"text", "DATE"}},
                                        Json{{"key", "core/environment"}, {"text", "ENV"}},
                                    })))})
        .empty());

  CHECK(suppliedByClaude("core/date"));
  CHECK(suppliedByClaude("core/environment"));
  CHECK_FALSE(suppliedByClaude("core/temp-dir"));
  CHECK_FALSE(suppliedByClaude("core/skill-guidance"));
}
