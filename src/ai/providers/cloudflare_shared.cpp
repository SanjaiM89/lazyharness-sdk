#include "ai/providers/cloudflare_shared.hpp"

#include <cctype>
#include <string>

#include "ai/provider_error.hpp"
#include "ai/route/endpoint.hpp"

namespace lazycode::ai::providers::cloudflare_shared {

namespace {

using Outcome = lazycode::Result<std::string, schema::AIError>;

schema::AIError invalid(const std::string &provider, const std::string &message) {
  return provider_error::configurationError(provider, message);
}

bool truthy(const std::optional<std::string> &value) { return value && !value->empty(); }

std::string encodeURIComponent(const std::string &value) {
  static constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  for (unsigned char character : value) {
    const bool keep = std::isalnum(character) != 0 || character == '-' || character == '_' ||
                      character == '.' || character == '!' || character == '~' || character == '*' ||
                      character == '\'' || character == '(' || character == ')';
    if (keep) {
      out.push_back(static_cast<char>(character));
      continue;
    }
    out.push_back('%');
    out.push_back(hex[character >> 4]);
    out.push_back(hex[character & 0x0f]);
  }
  return out;
}

}  // namespace

lazycode::Result<std::string, schema::AIError> accountId(const AccountURL &input, const std::string &provider,
                                                         const std::string &name) {
  if (truthy(input.accountId)) return Outcome::ok(*input.accountId);
  return Outcome::err(invalid(provider, name + ".configure requires accountId unless baseURL is supplied"));
}

lazycode::Result<std::string, schema::AIError> baseURL(const AccountURL &input, const std::string &provider,
                                                       const std::string &name) {
  if (truthy(input.baseURL)) return Outcome::ok(*input.baseURL);
  auto account = accountId(input, provider, name);
  if (!account) return account;
  return Outcome::ok("https://api.cloudflare.com/client/v4/accounts/" + encodeURIComponent(*account) + "/ai/v1");
}

lazycode::Result<std::string, schema::AIError> runBaseURL(const AccountURL &input, const std::string &provider,
                                                          const std::string &name) {
  auto base = baseURL(input, provider, name);
  if (!base) return base;
  const std::string url = route::endpoint::trimBaseUrl(*base);
  const std::string suffix = "/ai/v1";
  if (url.size() < suffix.size() || url.compare(url.size() - suffix.size(), suffix.size(), suffix) != 0) {
    return Outcome::err(
        invalid(provider, name + " needs accountId or a baseURL ending in /ai/v1 to derive the Run API base"));
  }
  return Outcome::ok(url.substr(0, url.size() - suffix.size()) + "/ai/run");
}

schema::LanguageModelCompatibility workersAICompatibility() {
  schema::LanguageModelCompatibility compatibility;
  compatibility.requireAssistantContent = true;
  return compatibility;
}

schema::LanguageModelCompatibility gatewayCompatibility(const std::string &modelID) {
  if (modelID.rfind("workers-ai/", 0) == 0) return workersAICompatibility();
  return {};
}

}  // namespace lazycode::ai::providers::cloudflare_shared
