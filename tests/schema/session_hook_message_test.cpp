#include <catch2/catch_test_macros.hpp>

#include "schema/session_hook_message.hpp"

using lazycode::schema::Json;
using namespace lazycode::schema::session_hook_message;

TEST_CASE("toHook renames native to providerMetadata on the message and content parts") {
  const Json message = {
      {"role", "assistant"},
      {"native", {{"openai", {{"id", "resp_1"}}}}},
      {"metadata", {{"native", "stored"}, {"providerMetadata", "stored-too"}}},
      {"content",
       {
           {{"type", "text"}, {"text", "hi"}, {"native", {{"openai", {{"item", 1}}}}}},
           {{"type", "reasoning"}, {"text", "thinking"}, {"providerMetadata", {{"keep", true}}}},
           {{"type", "tool-call"}, {"id", "call_1"}, {"input", Json::object()}, {"native", nullptr}},
       }},
  };

  const Json hooked = toHook(message);
  REQUIRE(hooked.is_object());
  CHECK(hooked.at("role") == "assistant");
  CHECK_FALSE(hooked.contains("native"));
  CHECK(hooked.at("providerMetadata") == Json({{"openai", {{"id", "resp_1"}}}}));
  CHECK(hooked.at("metadata") == Json({{"native", "stored"}, {"providerMetadata", "stored-too"}}));
  REQUIRE(hooked.at("content").is_array());
  CHECK(hooked.at("content").size() == 3);
  CHECK(hooked.at("content")[0].at("providerMetadata") == Json({{"openai", {{"item", 1}}}}));
  CHECK_FALSE(hooked.at("content")[0].contains("native"));
  CHECK(hooked.at("content")[1].at("providerMetadata") == Json({{"keep", true}}));
  CHECK_FALSE(hooked.at("content")[1].contains("native"));
  CHECK(hooked.at("content")[2].contains("providerMetadata"));
  CHECK(hooked.at("content")[2].at("providerMetadata").is_null());
  CHECK_FALSE(hooked.at("content")[2].contains("native"));
  // The input value is not mutated.
  CHECK(message.at("native") == Json({{"openai", {{"id", "resp_1"}}}}));
  CHECK(message.at("content")[0].at("native") == Json({{"openai", {{"item", 1}}}}));
}

TEST_CASE("toHook overwrites an existing providerMetadata when native is present") {
  const Json message = {
      {"content", Json::array()},
      {"native", {{"new", 1}}},
      {"providerMetadata", {{"old", 2}}},
  };

  const Json hooked = toHook(message);
  CHECK(hooked.at("providerMetadata") == Json({{"new", 1}}));
  CHECK_FALSE(hooked.contains("native"));

  const Json withoutNative = {
      {"content", Json::array()},
      {"providerMetadata", {{"old", 2}}},
  };
  const Json unchanged = toHook(withoutNative);
  CHECK(unchanged == withoutNative);
  CHECK(unchanged.at("providerMetadata") == Json({{"old", 2}}));
}

TEST_CASE("fromHook prefers the hook's native over providerMetadata and moves only when needed") {
  const Json message = {
      {"role", "user"},
      {"metadata", {{"native", "stored"}}},
      {"providerMetadata", {{"hook", 1}}},
      {"content", {{{"type", "text"}, {"text", "hello"}, {"providerMetadata", {{"p", 2}}}}}},
  };

  const Json restored = fromHook(message);
  CHECK(restored.at("native") == Json({{"hook", 1}}));
  CHECK_FALSE(restored.contains("providerMetadata"));
  CHECK(restored.at("metadata") == Json({{"native", "stored"}}));
  CHECK(restored.at("content")[0].at("native") == Json({{"p", 2}}));
  CHECK_FALSE(restored.at("content")[0].contains("providerMetadata"));

  const Json both = {
      {"content", Json::array()},
      {"native", {{"winner", "native"}}},
      {"providerMetadata", {{"loser", "hook"}}},
  };
  const Json keptNative = fromHook(both);
  CHECK(keptNative.at("native") == Json({{"winner", "native"}}));
  CHECK_FALSE(keptNative.contains("providerMetadata"));

  const Json onlyNative = {{"content", Json::array()}, {"native", {{"keep", true}}}};
  CHECK(fromHook(onlyNative) == onlyNative);
}

TEST_CASE("hook message round-trip moves keys back and keeps unrelated fields") {
  const Json message = {
      {"role", "assistant"},
      {"id", "msg_1"},
      {"native", {{"anthropic", {{"thinking", "sig"}}}}},
      {"content",
       {
           {{"type", "reasoning"}, {"text", "why"}, {"native", {{"anthropic", {{"signature", "s"}}}}}},
           {{"type", "text"}, {"text", "answer"}},
       }},
  };

  const Json restored = fromHook(toHook(message));
  CHECK(restored == message);
  CHECK(restored.at("native") == Json({{"anthropic", {{"thinking", "sig"}}}}));
  CHECK(restored.at("content")[0].at("native") ==
        Json({{"anthropic", {{"signature", "s"}}}}));
  CHECK_FALSE(restored.at("content")[0].contains("providerMetadata"));
}

TEST_CASE("hook message handles empty content and null metadata values") {
  const Json empty = {{"content", Json::array()}, {"native", nullptr}};
  const Json hooked = toHook(empty);
  CHECK(hooked.at("providerMetadata").is_null());
  CHECK_FALSE(hooked.contains("native"));
  const Json restored = fromHook(hooked);
  CHECK(restored.at("native").is_null());
  CHECK_FALSE(restored.contains("providerMetadata"));

  const Json partNull = {
      {"content", {{{"type", "text"}, {"text", "x"}, {"native", nullptr}, {"providerMetadata", 1}}}},
  };
  const Json moved = toHook(partNull);
  CHECK(moved.at("content")[0].at("providerMetadata").is_null());
  CHECK_FALSE(moved.at("content")[0].contains("native"));
}
