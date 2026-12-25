#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/form.hpp"

namespace lazycode::schema::provider_amazon_bedrock {

inline constexpr std::string_view providerID = "amazon-bedrock";
inline constexpr std::string_view nativePackagePrefix = "@opencode/ai/providers/amazon-bedrock";

// Ambient variables the AWS default credential chain uses. The values are
// checked for JS truthiness (present and non-empty).
inline constexpr std::array<std::string_view, 5> chainEnv = {
    "AWS_PROFILE",
    "AWS_ACCESS_KEY_ID",
    "AWS_WEB_IDENTITY_TOKEN_FILE",
    "AWS_CONTAINER_CREDENTIALS_RELATIVE_URI",
    "AWS_CONTAINER_CREDENTIALS_FULL_URI",
};

using EnvLookup = std::function<std::optional<std::string>(const std::string &)>;

// Scans only section names from the AWS config file (`config`) and shared
// credentials file (`credentials`), without resolving or validating profiles.
// Config sections other than `default` must use the `profile ` prefix; the
// credentials file uses bare names. Empty names are dropped and the unique
// result is sorted.
std::vector<std::string> scanProfiles(const std::optional<std::string> &configContent,
                                      const std::optional<std::string> &credentialsContent);

// The external AWS profile form field with discovered profile options.
form::StringField awsProfileField(const std::vector<std::string> &profiles);

// `package.startsWith("@opencode/ai/providers/amazon-bedrock")`.
bool isBedrockPackage(const std::string &package);

struct TransformInput {
  std::string package;
  std::string id;
  std::optional<std::string> integrationID;
  // "auto", "enabled" or "disabled".
  std::string activation;
  Json settings = Json::object();
  Json loginSettings = Json::object();
};

struct TransformResult {
  Json settings;
  std::string activation;

  bool operator==(const TransformResult &) const = default;
};

// Applies the provider transform when `package` is a Bedrock package:
// merges login profile metadata for the Bedrock integration, enables auto
// activation when the AWS chain has ambient configuration, defaults the
// region, moves `endpoint` to `baseURL` when no baseURL is set, and always
// deletes `endpoint`.
TransformResult transform(const TransformInput &input, const EnvLookup &env);

}  // namespace lazycode::schema::provider_amazon_bedrock
