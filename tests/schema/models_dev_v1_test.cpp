#include <catch2/catch_test_macros.hpp>

#include "schema/models_dev_v1.hpp"

namespace {

using lazycode::schema::Json;
using namespace lazycode::schema::models_dev::v1;

Json textModalities() { return Json{{"input", Json::array({"text"})}, {"output", Json::array({"text"})}}; }

Json emptyCost() {
  return Json{
      {"text",
       {{"input", {{"price", 0}, {"cache", Json::object()}, {"overrides", Json::array()}}},
        {"output", {{"price", 0}, {"overrides", Json::array()}}}}}};
}

}  // namespace

TEST_CASE("detects v1 catalogs by any provider npm field", "[schema][models-dev-v1]") {
  CHECK_FALSE(isV1(Json{{"openai", {{"id", "openai"}, {"models", Json::object()}}}}));
  CHECK(isV1(Json{{"openai", {{"id", "openai"}, {"npm", "@ai-sdk/openai"}}}}));
  CHECK(isV1(Json{
      {"v2", {{"id", "v2"}, {"models", Json::object()}}},
      {"v1", {{"id", "v1"}, {"npm", "@ai-sdk/openai"}}},
  }));
  CHECK_FALSE(isV1(Json{{"v1", {{"id", "v1"}, {"npm", 5}}}}));
  CHECK_FALSE(isV1(Json::array()));
}

TEST_CASE("converts v1 provider and model fields to v2", "[schema][models-dev-v1]") {
  const Json catalog = {
      {"v1",
       {
           {"id", "v1"},
           {"name", "V1"},
           {"env", Json::array({"KEY"})},
           {"npm", "@ai-sdk/openai"},
           {"api", "https://provider.example/v1"},
           {"models",
            {
                {"m",
                 {
                     {"id", "m"},
                     {"name", "M"},
                     {"release_date", "2026-01-01"},
                     {"family", "fam"},
                     {"status", "beta"},
                     {"reasoning", true},
                     {"reasoning_options",
                      Json::array({
                          {{"type", "toggle"}},
                          {{"type", "effort"}, {"values", Json::array({"low", nullptr, "null", "high"})}},
                          {{"type", "budget_tokens"}, {"min", 100}, {"max", 200}},
                      })},
                     {"temperature", false},
                     {"tool_call", true},
                     {"interleaved", {{"field", "reasoning_content"}}},
                     {"modalities", {{"input", Json::array({"text", "image"})}, {"output", Json::array({"text"})}}},
                     {"limit", {{"context", 1000}, {"output", 500}}},
                     {"provider",
                      {{"npm", "@ai-sdk/other"}, {"api", "https://model.example"}, {"shape", "responses"}}},
                     {"experimental",
                      {{"modes",
                        {{"fast",
                          {{"cost", {{"input", 1}, {"output", 2}}},
                           {"provider", {{"body", {{"a", 1}}}, {"headers", {{"X-Test", "1"}}}}}}}}}}},
                 }},
            }},
       }},
      {"v2",
       {
           {"id", "v2"},
           {"name", "V2"},
           {"env", Json::array()},
           {"models", {{"x", {{"id", "x"}}}}},
       }},
  };

  const Json out = toV2(catalog);
  REQUIRE(out.contains("v1"));
  const Json &provider = out.at("v1");
  CHECK(provider.at("id") == "v1");
  CHECK(provider.at("name") == "V1");
  CHECK(provider.at("env") == Json::array({"KEY"}));
  CHECK_FALSE(provider.contains("npm"));
  CHECK_FALSE(provider.contains("api"));
  REQUIRE(provider.at("models").contains("m"));

  const Json &model = provider.at("models").at("m");
  CHECK(model.at("id") == "m");
  CHECK(model.at("type") == "chat");
  CHECK(model.at("name") == "M");
  CHECK(model.at("family") == "fam");
  CHECK(model.at("release_date") == "2026-01-01");
  CHECK(model.at("status") == "beta");
  CHECK(model.at("modalities") == Json{{"input", Json::array({"text", "image"})}, {"output", Json::array({"text"})}});
  CHECK(model.at("limit") == Json{{"context", 1000}, {"output", 500}});
  CHECK_FALSE(model.contains("cost"));

  const Json &capabilities = model.at("capabilities");
  CHECK(capabilities.at("tools") == Json{{"supported", true}});
  CHECK(capabilities.at("temperature") == false);
  CHECK(capabilities.at("reasoning") ==
        Json{{"supported", true},
             {"toggle", true},
             {"effort", Json::array({"low", "high"})},
             {"budget", {{"min", 100}, {"max", 200}}}});

  CHECK(model.at("api") ==
        Json{{"responses",
              {{"base_url", "https://model.example"},
               {"sdk", {{"aisdk", "@ai-sdk/other"}}},
               {"compatibility", {{"reasoning_field", "reasoning_content"}}}}}});

  CHECK(model.at("experimental") ==
        Json{{"modes",
              {{"fast",
                {{"cost",
                  {{"text",
                    {{"input", {{"price", 1}, {"cache", Json::object()}, {"overrides", Json::array()}}},
                     {"output", {{"price", 2}, {"overrides", Json::array()}}}}}}},
                 {"body", {{"a", 1}}},
                 {"headers", {{"X-Test", "1"}}}}}}}});

  CHECK(out.at("v2") == catalog.at("v2"));
}

TEST_CASE("converts v1 costs and reasoning options", "[schema][models-dev-v1]") {
  const Json catalog = {
      {"p",
       {
           {"id", "p"},
           {"name", "P"},
           {"env", Json::array()},
           {"npm", "@ai-sdk/anthropic"},
           {"models",
            {
                {"tiered",
                 {
                     {"id", "tiered"},
                     {"name", "Tiered"},
                     {"release_date", "2026-01-01"},
                     {"cost",
                      {{"input", 3},
                       {"output", 4},
                       {"cache_read", 1},
                       {"cache_write", 2},
                       {"tiers",
                        Json::array({
                            {{"tier", {{"size", 200000}}}, {"input", 5}, {"cache_read", 0.5}},
                            {{"tier", {{"size", 500000}}}, {"output", 6}, {"cache_write", 1}},
                        })}}},
                 }},
                {"minimal",
                 {
                     {"id", "minimal"},
                     {"name", "Minimal"},
                     {"release_date", "2026-01-01"},
                     {"cost", Json::object()},
                 }},
                {"off",
                 {
                     {"id", "off"},
                     {"name", "Off"},
                     {"release_date", "2026-01-01"},
                     {"reasoning", false},
                     {"reasoning_options", Json::array({{{"type", "toggle"}}})},
                 }},
                {"empty",
                 {
                     {"id", "empty"},
                     {"name", "Empty"},
                     {"release_date", "2026-01-01"},
                     {"reasoning", true},
                     {"reasoning_options",
                      Json::array({
                          {{"type", "budget_tokens"}},
                          {{"type", "effort"}, {"values", Json::array()}},
                          {{"type", "toggle"}},
                      })},
                 }},
            }},
       }},
  };

  const Json models = toV2(catalog).at("p").at("models");
  const Json &tiered = models.at("tiered");
  const Json &cost = tiered.at("cost").at("text");
  CHECK(cost.at("input") ==
        Json{{"price", 3},
             {"cache", {{"read", 1}, {"write", 2}}},
             {"overrides",
              Json::array({
                  {{"when", {{"context", {{"gt", 200000}}}}}, {"price", 5}, {"cache", {{"read", 0.5}}}},
                  {{"when", {{"context", {{"gt", 500000}}}}}, {"cache", {{"write", 1}}}},
              })}});
  CHECK(cost.at("output") ==
        Json{{"price", 4},
             {"overrides",
              Json::array({
                  {{"when", {{"context", {{"gt", 200000}}}}}},
                  {{"when", {{"context", {{"gt", 500000}}}}}, {"price", 6}},
              })}});

  CHECK(models.at("minimal").at("cost") == emptyCost());
  CHECK(models.at("minimal").at("capabilities").at("reasoning") == Json{{"supported", false}});
  CHECK(models.at("off").at("capabilities").at("reasoning") == Json{{"supported", false}});
  CHECK(models.at("empty").at("capabilities").at("reasoning") ==
        Json{{"supported", true},
             {"toggle", true},
             {"effort", Json::array()},
             {"budget", Json::object()}});
  CHECK(models.at("minimal").at("modalities") == textModalities());
  CHECK(models.at("minimal").at("capabilities").at("tools") == Json{{"supported", false}});
  CHECK_FALSE(models.at("minimal").contains("family"));
  CHECK_FALSE(models.at("minimal").contains("status"));
  CHECK_FALSE(models.at("minimal").contains("limit"));
  CHECK_FALSE(models.at("minimal").at("capabilities").contains("temperature"));
  CHECK_FALSE(models.at("minimal").contains("experimental"));
}

TEST_CASE("maps v1 protocol selection and interleaved reasoning fields", "[schema][models-dev-v1]") {
  const Json catalog = {
      {"openai",
       {
           {"id", "openai"},
           {"name", "OpenAI"},
           {"env", Json::array()},
           {"npm", "@ai-sdk/openai"},
           {"api", "https://provider.example"},
           {"models",
            {
                {"default",
                 {
                     {"id", "default"},
                     {"name", "Default"},
                     {"release_date", "2026-01-01"},
                     {"interleaved", "reasoning"},
                 }},
                {"chat",
                 {
                     {"id", "chat"},
                     {"name", "Chat"},
                     {"release_date", "2026-01-01"},
                     {"provider", {{"shape", "chat-completions"}, {"api", ""}}},
                     {"interleaved", true},
                 }},
                {"empty-field",
                 {
                     {"id", "empty-field"},
                     {"name", "Empty Field"},
                     {"release_date", "2026-01-01"},
                     {"interleaved", {{"field", ""}}},
                 }},
            }},
       }},
      {"other",
       {
           {"id", "other"},
           {"name", "Other"},
           {"env", Json::array()},
           {"npm", "@ai-sdk/other"},
           {"models",
            {
                {"responses",
                 {
                     {"id", "responses"},
                     {"name", "Responses"},
                     {"release_date", "2026-01-01"},
                     {"provider", {{"shape", "responses"}}},
                 }},
            }},
       }},
  };

  const Json out = toV2(catalog);
  const Json &openai = out.at("openai").at("models");
  CHECK(openai.at("default").at("api") ==
        Json{{"responses",
              {{"base_url", "https://provider.example"},
               {"sdk", {{"aisdk", "@ai-sdk/openai"}}},
               {"compatibility", {{"reasoning_field", "reasoning"}}}}}});
  CHECK(openai.at("chat").at("api") ==
        Json{{"chat-completions", {{"base_url", ""}, {"sdk", {{"aisdk", "@ai-sdk/openai"}}}}}});
  CHECK(openai.at("empty-field").at("api") ==
        Json{{"responses", {{"base_url", "https://provider.example"}, {"sdk", {{"aisdk", "@ai-sdk/openai"}}}}}});
  CHECK(out.at("other").at("models").at("responses").at("api") ==
        Json{{"responses", {{"base_url", ""}, {"sdk", {{"aisdk", "@ai-sdk/other"}}}}}});
}

TEST_CASE("skips undecodable v1 providers and models while preserving other entries", "[schema][models-dev-v1]") {
  const Json catalog = {
      {"bad-provider", {{"npm", "@ai-sdk/openai"}, {"name", "Missing Id"}}},
      {"non-string-npm", {{"id", "x"}, {"npm", 5}, {"models", Json::object()}}},
      {"good",
       {
           {"id", "good"},
           {"name", "Good"},
           {"env", Json::array()},
           {"npm", "@ai-sdk/openai"},
           {"models",
            {
                {"ok", {{"id", "ok"}, {"name", "Ok"}, {"release_date", "2026-01-01"}}},
                {"bad-type", {{"id", "bad-type"}, {"name", "Bad"}, {"release_date", "2026-01-01"}, {"type", 5}}},
                {"missing-date", {{"id", "missing-date"}, {"name", "Missing"}}},
                {"bad-interleaved",
                 {{"id", "bad"}, {"name", "Bad"}, {"release_date", "2026-01-01"}, {"interleaved", 5}}},
                {"bad-headers",
                 {{"id", "bad-headers"},
                  {"name", "Bad"},
                  {"release_date", "2026-01-01"},
                  {"experimental",
                   {{"modes", {{"fast", {{"provider", {{"headers", {{"X", 1}}}}}}}}}}}}},
                {"bad-limit",
                 {{"id", "bad-limit"},
                  {"name", "Bad"},
                  {"release_date", "2026-01-01"},
                  {"limit", {{"context", "large"}}}}},
                {"bad-modalities",
                 {{"id", "bad-modalities"},
                  {"name", "Bad"},
                  {"release_date", "2026-01-01"},
                  {"modalities", {{"input", Json::array({"text"})}}}}}, 
            }},
       }},
  };

  const Json out = toV2(catalog);
  CHECK_FALSE(out.contains("bad-provider"));
  CHECK(out.at("non-string-npm") == catalog.at("non-string-npm"));
  REQUIRE(out.contains("good"));
  const Json &models = out.at("good").at("models");
  CHECK(models.size() == 1);
  CHECK(models.contains("ok"));
  CHECK_FALSE(models.contains("bad-type"));
  CHECK_FALSE(models.contains("missing-date"));
  CHECK_FALSE(models.contains("bad-interleaved"));
  CHECK_FALSE(models.contains("bad-headers"));
  CHECK_FALSE(models.contains("bad-limit"));
  CHECK_FALSE(models.contains("bad-modalities"));
}
