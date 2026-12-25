#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <optional>
#include <string>

#include "ai/thinking_signature.hpp"

using namespace lazycode::ai;
using namespace lazycode::ai::thinking_signature;
using lazycode::schema::model::Ref;

namespace {

Resolved resolved(std::string providerID, std::string id, std::optional<std::string> baseURL = std::nullopt,
                  std::optional<std::string> variant = std::nullopt) {
  Resolved out;
  out.ref = Ref{std::move(id), std::move(providerID), std::move(variant)};
  if (baseURL) out.model.api.baseURL = api::BaseURL{std::move(*baseURL)};
  return out;
}

schema::LanguageModelCompatibility compatibility(bool requireSignature) {
  schema::LanguageModelCompatibility out;
  out.requireSignature = requireSignature;
  return out;
}

}  // namespace

TEST_CASE("requires signatures after rejection unless compatibility already decides") {
  Service service;

  const auto untouched = resolved("gateway", "glm-4.6", "https://gateway.test/v1");
  const auto beforeReject = service.apply(untouched);
  CHECK_FALSE(beforeReject.model.compatibility.has_value());

  service.reject(untouched);
  const auto learned = service.apply(untouched);
  REQUIRE(learned.model.compatibility.has_value());
  CHECK(learned.model.compatibility->requireSignature == std::optional<bool>(true));
  CHECK(learned.ref == untouched.ref);
  REQUIRE(learned.model.api.baseURL.has_value());
  REQUIRE(untouched.model.api.baseURL.has_value());
  CHECK(std::get<std::string>(*learned.model.api.baseURL) ==
        std::get<std::string>(*untouched.model.api.baseURL));

  auto explicitFalse = resolved("gateway", "glm-4.6", "https://gateway.test/v1");
  explicitFalse.model.compatibility = compatibility(false);
  service.reject(explicitFalse);
  const auto keptFalse = service.apply(explicitFalse);
  REQUIRE(keptFalse.model.compatibility.has_value());
  CHECK(keptFalse.model.compatibility->requireSignature == std::optional<bool>(false));

  auto explicitTrue = resolved("gateway", "glm-4.6", "https://gateway.test/v1");
  explicitTrue.model.compatibility = compatibility(true);
  const auto keptTrue = service.apply(explicitTrue);
  REQUIRE(keptTrue.model.compatibility.has_value());
  CHECK(keptTrue.model.compatibility->requireSignature == std::optional<bool>(true));
}

TEST_CASE("learns per route across sessions and preserves other compatibility fields") {
  Service service;
  const auto route = resolved("gateway", "glm-4.6", "https://gateway.test/v1");
  service.reject(route);

  const auto variantRoute = resolved("gateway", "glm-4.6", "https://gateway.test/v1", "high");
  const auto learned = service.apply(variantRoute);
  REQUIRE(learned.model.compatibility.has_value());
  CHECK(learned.model.compatibility->requireSignature == std::optional<bool>(true));

  auto configured = resolved("gateway", "glm-4.6", "https://gateway.test/v1");
  configured.model.compatibility = schema::LanguageModelCompatibility{};
  configured.model.compatibility->reasoningField = "reasoning_content";
  const auto merged = service.apply(configured);
  REQUIRE(merged.model.compatibility.has_value());
  CHECK(merged.model.compatibility->reasoningField == std::optional<std::string>("reasoning_content"));
  CHECK(merged.model.compatibility->requireSignature == std::optional<bool>(true));

  const auto otherBase = service.apply(resolved("gateway", "glm-4.6", "https://other.test/v1"));
  CHECK_FALSE(otherBase.model.compatibility.has_value());
  const auto otherModel = service.apply(resolved("gateway", "glm-5", "https://gateway.test/v1"));
  CHECK_FALSE(otherModel.model.compatibility.has_value());
  const auto otherProvider = service.apply(resolved("other", "glm-4.6", "https://gateway.test/v1"));
  CHECK_FALSE(otherProvider.model.compatibility.has_value());
  const auto noBase = service.apply(resolved("gateway", "glm-4.6"));
  CHECK_FALSE(noBase.model.compatibility.has_value());
}

TEST_CASE("treats function base URLs like an absent base URL in the route key") {
  Service service;
  const auto noBase = resolved("gateway", "glm-4.6");
  service.reject(noBase);

  auto dynamic = resolved("gateway", "glm-4.6");
  dynamic.model.api.baseURL = api::BaseURL{std::function<std::optional<std::string>(const std::string &)>(
      [](const std::string &) -> std::optional<std::string> { return "https://dynamic.test/v1"; })};

  const auto learned = service.apply(dynamic);
  REQUIRE(learned.model.compatibility.has_value());
  CHECK(learned.model.compatibility->requireSignature == std::optional<bool>(true));
}
