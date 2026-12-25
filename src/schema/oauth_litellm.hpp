#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "schema/credential.hpp"

namespace lazycode::schema::oauth_litellm {

inline constexpr std::string_view providerID = "litellm";

struct ProviderRef {
  std::string id;
  std::optional<std::string> canonical;

  bool operator==(const ProviderRef &) const = default;
};

// What renewing and revoking a sign-in need, kept on its credential.
struct SignIn {
  std::string baseURL;
  std::string clientID;
  std::string tokenEndpoint;
  std::string revocationEndpoint;
  std::string resource;
  std::optional<std::string> userID;
  std::optional<std::string> teamID;
  std::optional<std::string> teamName;

  bool operator==(const SignIn &) const = default;
};

// Strict decoding of the sign-in metadata. Missing or non-string required
// fields fail; known optional fields must be strings when present. Unknown
// keys are ignored, matching the open Effect schema struct.
std::optional<SignIn> decodeSignIn(const Json &value);
std::optional<SignIn> decodeSignIn(const credential::Metadata &metadata);
std::optional<SignIn> decodeSignIn(const std::optional<credential::Metadata> &metadata);

// Whether a provider is LiteLLM itself or a named gateway configured with
// `litellm` as its canonical provider.
bool isLiteLLMProvider(const ProviderRef &provider);

// A saved LiteLLM browser sign-in belongs to its proxy even if the configured
// provider is renamed or repointed. Other providers' credentials and LiteLLM
// keys always pass; undecodable LiteLLM browser metadata fails closed.
bool acceptsLiteLLMToken(const std::optional<credential::Value> &credential, const Json &url,
                         const ProviderRef &provider);

}  // namespace lazycode::schema::oauth_litellm
