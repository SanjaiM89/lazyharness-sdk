#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ai/api.hpp"
#include "ai/api_internal.hpp"
#include "ai/model.hpp"
#include "ai/route/wire.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace api_internal = lazycode::ai::api_internal;
namespace model = lazycode::ai::model;

api::LanguageApi languageApi() {
  api::LanguageApi value;
  value.name = "chat-completions";
  value.host.metadataKey = "openai";
  return value;
}

model::Model languageModel(const api::LanguageApi &value) {
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "m1";
  out.provider = "openai";
  out.language = model::LanguageFields{.api = value};
  return out;
}

}  // namespace

TEST_CASE("resolves a base URL when the model is made", "[api-internal]") {
  api::LanguageApi value = languageApi();
  value.host.baseURL = api::BaseURL(std::function<std::optional<std::string>(const std::string &)>(
      [](const std::string &id) -> std::optional<std::string> { return "https://" + id + ".test"; }));
  const auto viewed = api_internal::view(value, "m1");
  REQUIRE(api::baseURL(viewed.host.baseURL, "m1") == std::optional<std::string>("https://m1.test"));

  // A thunk that names no host leaves it unset.
  api::LanguageApi missing = languageApi();
  missing.host.baseURL = api::BaseURL(std::function<std::optional<std::string>(const std::string &)>(
      [](const std::string &) -> std::optional<std::string> { return std::nullopt; }));
  REQUIRE(!api_internal::view(missing, "m").host.baseURL.has_value());

  // A fixed base URL is kept as is.
  api::LanguageApi fixed = languageApi();
  fixed.host.baseURL = api::BaseURL(std::string("https://fixed.test"));
  REQUIRE(api::baseURL(api_internal::view(fixed, "m").host.baseURL, "m") ==
          std::optional<std::string>("https://fixed.test"));
}

TEST_CASE("a language API is custom when it has no wire", "[api-internal]") {
  const api::LanguageApi value = languageApi();
  REQUIRE(api_internal::isCustom(value));
  REQUIRE(!api_internal::httpApi(languageModel(value)).has_value());
}

TEST_CASE("the built-in API behind a model carries its protocol and transport", "[api-internal]") {
  api::LanguageApi value = languageApi();
  value.wire = std::make_shared<api::LanguageWire>();
  value.wire->protocol.nativeKeys = {"reasoningEffort"};
  value.wire->transport.id = "http-json";
  REQUIRE(!api_internal::isCustom(value));

  const auto wire = api_internal::httpApi(languageModel(value));
  REQUIRE(wire.has_value());
  REQUIRE(wire->transport.id == "http-json");
  REQUIRE(wire->protocol.nativeKeys == std::vector<std::string>{"reasoningEffort"});

  // A media model has no language wire.
  model::Model media;
  media.kind = api::Kind::image;
  REQUIRE(!api_internal::httpApi(media).has_value());
}

TEST_CASE("builds a language API from a protocol and framing", "[api-internal]") {
  lazycode::ai::route::HttpInput input;
  input.name = "messages";
  input.protocol.nativeKeys = {"thinking"};
  input.path.path = std::string("/messages");
  input.framing = lazycode::ai::route::framing::sse;

  const auto built = lazycode::ai::route::http(std::move(input));
  REQUIRE(built.name == "messages");
  REQUIRE(built.host.nativeKeys == std::vector<std::string>{"thinking"});
  REQUIRE(built.wire != nullptr);
  REQUIRE(built.wire->transport.id == "http-json");
}
