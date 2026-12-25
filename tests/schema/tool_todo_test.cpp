#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/tool_todo.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::tool_todo;

TEST_CASE("todo tool exposes the native schema and codemode opt-out", "[tool-todo]") {
  CHECK(name == "todowrite");
  CHECK_FALSE(codemode);
  CHECK(description().starts_with("Create and update a todo list for the current session."));
  CHECK(description().find("- Send the full list on every call; it replaces the previous one.") != std::string::npos);

  const Json &schema = inputSchema();
  REQUIRE(schema.contains("properties"));
  REQUIRE(schema["properties"].contains("todos"));
  CHECK(schema["properties"]["todos"]["type"] == "array");
  CHECK(schema["properties"]["todos"]["items"]["required"] == Json::array({"content", "status"}));
  CHECK(schema["properties"]["todos"]["items"]["properties"]["status"]["enum"] ==
        Json::array({"pending", "in_progress", "completed", "cancelled"}));
}

TEST_CASE("todo tool summarizes an update", "[tool-todo]") {
  const std::vector<Info> todos{
      Info{.content = "Write tests", .status = Status::in_progress},
      Info{.content = "Ship it", .status = Status::pending},
      Info{.content = "Read the code", .status = Status::completed},
      Info{.content = "Rewrite everything", .status = Status::cancelled},
  };
  CHECK(summarize(todos) ==
        "Todos updated: 1/4 completed, 1 in progress, 1 pending, 1 cancelled. In progress: \"Write tests\"");

  const Execution result = execute(Input{.todos = todos});
  CHECK(result.content == summarize(todos));
  CHECK(result.output.todos == todos);
  CHECK(result.metadata == Json{{"todos", Json::array({Json{{"content", "Write tests"}, {"status", "in_progress"}},
                                                         Json{{"content", "Ship it"}, {"status", "pending"}},
                                                         Json{{"content", "Read the code"}, {"status", "completed"}},
                                                         Json{{"content", "Rewrite everything"},
                                                              {"status", "cancelled"}}})}});
}

TEST_CASE("todo tool summary omits empty groups and quotes active items", "[tool-todo]") {
  CHECK(summarize({}) == "Todos cleared");
  CHECK(summarize({Info{.content = "Done", .status = Status::completed}}) == "Todos updated: 1/1 completed");
  CHECK(summarize({Info{.content = "Waiting", .status = Status::pending}}) ==
        "Todos updated: 0/1 completed, 1 pending");
  CHECK(summarize({Info{.content = "Dropped", .status = Status::cancelled}}) ==
        "Todos updated: 0/1 completed, 1 cancelled");
  const std::string first = "Say \"hi\"\nnow";
  const std::string second = "Check\tspacing";
  CHECK(summarize({Info{.content = first, .status = Status::in_progress},
                   Info{.content = second, .status = Status::in_progress},
                   Info{.content = "Done", .status = Status::completed}}) ==
        "Todos updated: 1/3 completed, 2 in progress. In progress: \"Say \\\"hi\\\"\\nnow\", \"Check\\tspacing\"");
}

TEST_CASE("todo tool codecs validate statuses and required fields", "[tool-todo]") {
  const Input input{.todos = {Info{.content = "Write tests", .status = Status::in_progress},
                              Info{.content = "Ship it", .status = Status::pending}}};
  const Json encoded = encodeValue(input);
  CHECK(encoded == Json{{"todos", Json::array({Json{{"content", "Write tests"}, {"status", "in_progress"}},
                                               Json{{"content", "Ship it"}, {"status", "pending"}}})}});
  CHECK(decode<Input>(encoded).value() == input);
  CHECK(decode<Output>(encoded).value() == Output{.todos = input.todos});

  for (const auto &[text, status] : std::vector<std::pair<std::string, Status>>{
           {"pending", Status::pending},
           {"in_progress", Status::in_progress},
           {"completed", Status::completed},
           {"cancelled", Status::cancelled}}) {
    CHECK(statusFromString(text) == status);
    CHECK(toString(status) == text);
  }
  CHECK_FALSE(statusFromString("done").has_value());
  CHECK_FALSE(decode<Input>(Json{{"todos", Json::array({Json{{"content", "x"}, {"status", "done"}}})}}).hasValue());
  CHECK_FALSE(decode<Input>(Json{{"todos", Json::array({Json{{"status", "pending"}}})}}).hasValue());
  CHECK_FALSE(decode<Input>(Json::object()).hasValue());
}
