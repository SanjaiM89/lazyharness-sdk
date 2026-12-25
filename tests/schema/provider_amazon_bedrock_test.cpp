#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>

#include "schema/provider_amazon_bedrock.hpp"

using lazycode::schema::Json;
using lazycode::schema::encodeValue;
using lazycode::schema::form::Field;
using namespace lazycode::schema::provider_amazon_bedrock;

namespace {

EnvLookup envFrom(const std::map<std::string, std::string> &values) {
  return [values](const std::string &name) -> std::optional<std::string> {
    const auto found = values.find(name);
    if (found == values.end()) return std::nullopt;
    return found->second;
  };
}

TransformInput bedrockInput(Json settings = Json::object()) {
  TransformInput input;
  input.package = "@opencode/ai/providers/amazon-bedrock";
  input.id = "amazon-bedrock";
  input.activation = "auto";
  input.settings = std::move(settings);
  return input;
}

}  // namespace

TEST_CASE("bedrock profile scanning reads config and credentials sections", "[provider-amazon-bedrock]") {
  const std::string config = "[default]\nregion = us-east-1\n[profile work]\nregion = us-west-2\n"
                             "[profile  spaced  ]\nsso_start_url = x\n[other]\n[profile]\n";
  const std::string credentials = "[default]\naws_access_key_id = x\n[ personal ]\n[work]\n";
  const std::vector<std::string> profiles = scanProfiles(config, credentials);
  CHECK(profiles == std::vector<std::string>{"default", "personal", "spaced", "work"});

  // No content or missing bracket endings produce no profiles.
  CHECK(scanProfiles(std::nullopt, std::nullopt).empty());
  CHECK(scanProfiles(std::optional<std::string>{""}, std::optional<std::string>{"[unterminated\n[a]\r\n"}) ==
        std::vector<std::string>{"a"});
  CHECK(scanProfiles(std::optional<std::string>{""}, std::optional<std::string>{"[unterminated\n[]\n"}).empty());

  // CRLF and CR line endings and leading whitespace are handled; duplicate names are removed.
  const std::vector<std::string> lineEndings =
      scanProfiles(std::optional<std::string>{"  [profile crlf]\r\n"}, std::optional<std::string>{"[crlf]\r[cr]\r"});
  CHECK(lineEndings == std::vector<std::string>{"cr", "crlf"});

  // Config sections without the `profile ` prefix and empty section names are ignored.
  CHECK(scanProfiles(std::optional<std::string>{"[\n[a b]\n[ profile ]\n[profiles]\n"}, std::nullopt).empty());

  // Single profile description and options.
  const Json single = encodeValue(Field{awsProfileField({"work"})});
  CHECK(single == Json{{"type", "string"},
                       {"key", "profile"},
                       {"title", "AWS profile"},
                       {"description", "Found 1 profile in your AWS configuration."},
                       {"required", true},
                       {"minLength", 1},
                       {"pattern", "\\S"},
                       {"placeholder", "Profile name"},
                       {"custom", true},
                       {"options", Json::array({{{"value", "work"}, {"label", "work"}}})}});

  const Json multiple = encodeValue(Field{awsProfileField({"dev", "prod"})});
  CHECK(multiple["description"] == "Found 2 profiles in your AWS configuration.");
  CHECK(multiple["options"] ==
        Json::array({{{"value", "dev"}, {"label", "dev"}}, {{"value", "prod"}, {"label", "prod"}}}));

  const Json none = encodeValue(Field{awsProfileField({})});
  CHECK(none["description"] == "No profiles found in your AWS configuration.");
  CHECK(none["options"] == Json::array());
}

TEST_CASE("bedrock provider transform merges profile login, enables chain and fixes region and endpoint",
          "[provider-amazon-bedrock]") {
  CHECK(isBedrockPackage("@opencode/ai/providers/amazon-bedrock"));
  CHECK(isBedrockPackage("@opencode/ai/providers/amazon-bedrock-v2"));
  CHECK_FALSE(isBedrockPackage("@opencode/ai/providers/openai"));
  CHECK_FALSE(isBedrockPackage("aisdk:amazon-bedrock"));

  // Empty environment: auto stays auto and region defaults.
  const TransformResult plain = transform(bedrockInput(), envFrom({}));
  CHECK(plain.activation == "auto");
  CHECK(plain.settings == Json{{"region", "us-east-1"}});

  // Every chain env variable enables auto activation when truthy.
  for (const std::string_view name : chainEnv) {
    const auto result = transform(bedrockInput(), envFrom({{std::string(name), "value"}}));
    CHECK(result.activation == "enabled");
    CHECK(result.settings == Json{{"region", "us-east-1"}});
  }
  // Empty chain values are falsy.
  CHECK(transform(bedrockInput(), envFrom({{"AWS_PROFILE", ""}})).activation == "auto");

  // Explicit activation values are not changed.
  TransformInput disabled = bedrockInput();
  disabled.activation = "disabled";
  CHECK(transform(disabled, envFrom({{"AWS_PROFILE", "x"}})).activation == "disabled");
  TransformInput enabled = bedrockInput();
  enabled.activation = "enabled";
  CHECK(transform(enabled, envFrom({})).activation == "enabled");

  // Login settings apply only to the Bedrock integration id.
  TransformInput withLogin = bedrockInput();
  withLogin.loginSettings = Json{{"profile", "work"}};
  const TransformResult loginResult = transform(withLogin, envFrom({}));
  CHECK(loginResult.settings == Json{{"profile", "work"}, {"region", "us-east-1"}});
  CHECK(loginResult.activation == "enabled");

  TransformInput otherIntegration = withLogin;
  otherIntegration.integrationID = "custom-integration";
  const TransformResult otherResult = transform(otherIntegration, envFrom({}));
  CHECK(otherResult.settings == Json{{"region", "us-east-1"}});
  CHECK(otherResult.activation == "auto");

  // integrationID takes precedence over provider id.
  TransformInput explicitBedrock = bedrockInput();
  explicitBedrock.id = "bedrock-alias";
  explicitBedrock.integrationID = "amazon-bedrock";
  explicitBedrock.loginSettings = Json{{"profile", "sso"}};
  CHECK(transform(explicitBedrock, envFrom({})).settings ==
        Json{{"profile", "sso"}, {"region", "us-east-1"}});

  // Configured profile truthy enables activation even on non-Bedrock integration id.
  TransformInput configuredProfile = bedrockInput(Json{{"profile", "work"}});
  configuredProfile.integrationID = "other";
  CHECK(transform(configuredProfile, envFrom({})).activation == "enabled");
  // Non-string profile does not count as chain configuration.
  CHECK(transform(bedrockInput(Json{{"profile", 5}}), envFrom({})).activation == "auto");

  // Region resolution: AWS_REGION ?? AWS_DEFAULT_REGION ?? us-east-1; nullish keeps empty strings.
  CHECK(transform(bedrockInput(), envFrom({{"AWS_REGION", "eu-west-1"}, {"AWS_DEFAULT_REGION", "us-west-1"}}))
            .settings["region"] == "eu-west-1");
  CHECK(transform(bedrockInput(), envFrom({{"AWS_DEFAULT_REGION", "us-west-1"}})).settings["region"] ==
        "us-west-1");
  CHECK(transform(bedrockInput(), envFrom({{"AWS_REGION", ""}, {"AWS_DEFAULT_REGION", "us-west-1"}}))
            .settings["region"] == "");
  // Configured region string (including empty) is preserved; non-string is replaced.
  CHECK(transform(bedrockInput(Json{{"region", "model-region"}}), envFrom({})).settings["region"] == "model-region");
  CHECK(transform(bedrockInput(Json{{"region", ""}}), envFrom({})).settings["region"] == "");
  CHECK(transform(bedrockInput(Json{{"region", 5}}), envFrom({})).settings["region"] == "us-east-1");

  // Endpoint moves to baseURL only when baseURL is not a string; endpoint is always deleted.
  const TransformResult moved =
      transform(bedrockInput(Json{{"endpoint", "https://bedrock.example"}}), envFrom({}));
  CHECK(moved.settings == Json{{"baseURL", "https://bedrock.example"}, {"region", "us-east-1"}});
  CHECK_FALSE(moved.settings.contains("endpoint"));

  const TransformResult keepBase =
      transform(bedrockInput(Json{{"baseURL", "https://base.example"}, {"endpoint", "https://endpoint.example"}}),
                envFrom({}));
  CHECK(keepBase.settings == Json{{"baseURL", "https://base.example"}, {"region", "us-east-1"}});

  // Non-string baseURL is replaced; non-string endpoint is deleted without setting baseURL.
  CHECK(transform(bedrockInput(Json{{"baseURL", 5}, {"endpoint", "https://endpoint.example"}}), envFrom({}))
            .settings == Json{{"baseURL", "https://endpoint.example"}, {"region", "us-east-1"}});
  CHECK(transform(bedrockInput(Json{{"baseURL", 5}, {"endpoint", 6}}), envFrom({})).settings ==
        Json{{"baseURL", 5}, {"region", "us-east-1"}});
  CHECK(transform(bedrockInput(Json{{"endpoint", 6}}), envFrom({})).settings == Json{{"region", "us-east-1"}});

  // Non-Bedrock packages are left unchanged.
  TransformInput nonBedrock = bedrockInput(Json{{"endpoint", "https://x"}});
  nonBedrock.package = "@opencode/ai/providers/openai";
  nonBedrock.loginSettings = Json{{"profile", "work"}};
  const TransformResult untouched = transform(nonBedrock, envFrom({{"AWS_PROFILE", "x"}}));
  CHECK(untouched.activation == "auto");
  CHECK(untouched.settings == Json{{"endpoint", "https://x"}});
}
