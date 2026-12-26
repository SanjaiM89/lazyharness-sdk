#include <catch2/catch_test_macros.hpp>

#include <array>
#include <optional>
#include <string>
#include <variant>

#include "ai/providers/cloudflare_shared.hpp"
#include "ai/schema/errors.hpp"

namespace {

namespace cf = lazycode::ai::providers::cloudflare_shared;
namespace ais = lazycode::ai::schema;

void requireConfigurationError(const lazycode::Result<std::string, ais::AIError> &result,
                               const std::string &provider, const std::string &message) {
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(ais::tag(result.error().reason) == "ProviderConfiguration");
  const auto &reason = std::get<ais::ProviderConfiguration>(result.error().reason);
  REQUIRE(reason.provider == provider);
  REQUIRE(reason.message == message);
}

}  // namespace

TEST_CASE("Cloudflare shared helpers derive account, OpenAI-compatible and Run API base URLs", "[cloudflare][shared]") {
  REQUIRE(cf::gatewayAuthEnvVars == std::array<std::string_view, 2>{"CLOUDFLARE_API_TOKEN", "CF_AIG_TOKEN"});
  REQUIRE(cf::workersAIAuthEnvVars ==
          std::array<std::string_view, 3>{"CLOUDFLARE_API_KEY", "CLOUDFLARE_WORKERS_AI_TOKEN",
                                          "CLOUDFLARE_API_TOKEN"});

  const cf::AccountURL account{{"acc/1 x"}, std::nullopt};
  const auto resolvedAccount = cf::accountId(account, "cloudflare-ai-gateway", "CloudflareAIGateway");
  REQUIRE(resolvedAccount);
  REQUIRE(resolvedAccount.value() == "acc/1 x");

  const auto fromAccount = cf::baseURL(account, "cloudflare-ai-gateway", "CloudflareAIGateway");
  REQUIRE(fromAccount);
  REQUIRE(fromAccount.value() == "https://api.cloudflare.com/client/v4/accounts/acc%2F1%20x/ai/v1");

  const auto runFromAccount = cf::runBaseURL(account, "cloudflare-workers-ai", "CloudflareWorkersAI");
  REQUIRE(runFromAccount);
  REQUIRE(runFromAccount.value() == "https://api.cloudflare.com/client/v4/accounts/acc%2F1%20x/ai/run");

  const cf::AccountURL custom{std::nullopt, "https://gateway.proxy.test/custom"};
  const auto fromCustom = cf::baseURL(custom, "cloudflare-ai-gateway", "CloudflareAIGateway");
  REQUIRE(fromCustom);
  REQUIRE(fromCustom.value() == "https://gateway.proxy.test/custom");
  const auto baseWins = cf::baseURL(cf::AccountURL{"ignored", "https://gateway.proxy.test/custom"},
                                    "cloudflare-ai-gateway", "CloudflareAIGateway");
  REQUIRE(baseWins);
  REQUIRE(baseWins.value() == "https://gateway.proxy.test/custom");

  const cf::AccountURL runCustom{std::nullopt, "https://api.cloudflare.com/client/v4/accounts/acc/ai/v1///"};
  const auto run = cf::runBaseURL(runCustom, "cloudflare-workers-ai", "CloudflareWorkersAI");
  REQUIRE(run);
  REQUIRE(run.value() == "https://api.cloudflare.com/client/v4/accounts/acc/ai/run");

  const cf::AccountURL missing{};
  requireConfigurationError(cf::accountId(missing, "cloudflare-workers-ai", "CloudflareWorkersAI"),
                            "cloudflare-workers-ai",
                            "CloudflareWorkersAI.configure requires accountId unless baseURL is supplied");
  requireConfigurationError(cf::baseURL(missing, "cloudflare-workers-ai", "CloudflareWorkersAI"),
                            "cloudflare-workers-ai",
                            "CloudflareWorkersAI.configure requires accountId unless baseURL is supplied");
  requireConfigurationError(cf::accountId(cf::AccountURL{"", std::nullopt}, "cloudflare-workers-ai",
                                          "CloudflareWorkersAI"),
                            "cloudflare-workers-ai",
                            "CloudflareWorkersAI.configure requires accountId unless baseURL is supplied");

  requireConfigurationError(cf::runBaseURL(cf::AccountURL{std::nullopt, "https://gateway.proxy.test/v1"},
                                           "cloudflare-workers-ai", "CloudflareWorkersAI"),
                            "cloudflare-workers-ai",
                            "CloudflareWorkersAI needs accountId or a baseURL ending in /ai/v1 to derive the Run API base");
}

TEST_CASE("Cloudflare shared compatibility requires assistant content only for Workers AI models", "[cloudflare][shared]") {
  const auto workers = cf::workersAICompatibility();
  REQUIRE(workers.requireAssistantContent == std::optional<bool>(true));
  REQUIRE(workers.reasoningField == std::nullopt);

  const auto prefixed = cf::gatewayCompatibility("workers-ai/@cf/openai/gpt-oss-120b");
  REQUIRE(prefixed.requireAssistantContent == std::optional<bool>(true));

  const auto other = cf::gatewayCompatibility("xai/grok-4.6");
  REQUIRE(other.requireAssistantContent == std::nullopt);
  REQUIRE(other == lazycode::ai::schema::LanguageModelCompatibility{});
}
