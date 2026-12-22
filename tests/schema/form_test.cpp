#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/form.hpp"

using namespace lazycode::schema;
namespace form_ns = lazycode::schema::form;

TEST_CASE("decodes form fields and requires a non-empty list", "[form]") {
  const Json value = Json::array({
      Json{{"key", "email"}, {"type", "string"}, {"format", "email"}, {"required", true}},
      Json{{"key", "count"}, {"type", "integer"}, {"minimum", 1}},
      Json{{"key", "tags"}, {"type", "multiselect"}, {"options", Json::array({{{"value", "a"}, {"label", "A"}}})}},
  });
  const form_ns::Fields fields = decodeSync<form_ns::Fields>(value);
  REQUIRE(fields.items.size() == 3);
  REQUIRE(std::holds_alternative<form_ns::StringField>(fields.items[0]));
  REQUIRE(std::get<form_ns::StringField>(fields.items[0]).format == std::optional<std::string>("email"));
  REQUIRE(encode(fields) == value);

  REQUIRE_THROWS_AS(decodeSync<form_ns::Fields>(Json::array()), DecodeFailure);
}

TEST_CASE("round-trips form info", "[form]") {
  const Json value = Json{{"id", "frm_1"},
                         {"sessionID", "ses_1"},
                         {"title", "Sign in"},
                         {"metadata", Json{{"k", 1}}},
                         {"fields", Json::array({{{"key", "a"}, {"type", "boolean"}}})}};
  const form_ns::Info info = decodeSync<form_ns::Info>(value);
  REQUIRE(info.id == "frm_1");
  REQUIRE(info.metadata->at("k") == 1);
  REQUIRE(encode(info) == value);
}

TEST_CASE("decodes the form state tagged union", "[form]") {
  REQUIRE(std::holds_alternative<form_ns::Pending>(decodeSync<form_ns::State>(Json{{"status", "pending"}})));
  const auto answered =
      decodeSync<form_ns::State>(Json{{"status", "answered"}, {"answer", Json{{"a", "x"}}}});
  REQUIRE(std::get<form_ns::Answered>(answered).answer.at("a") == form_ns::Value("x"));
  const auto cancelled = decodeSync<form_ns::State>(Json{{"status", "cancelled"}});
  REQUIRE_FALSE(std::get<form_ns::Cancelled>(cancelled).message.has_value());
  REQUIRE_THROWS_AS(decodeSync<form_ns::State>(Json{{"status", "unknown"}}), DecodeFailure);
}
